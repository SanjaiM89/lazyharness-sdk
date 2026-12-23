#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <exception>
#include <optional>
#include <stdexcept>
#include <string>

#include "schema/tool.hpp"
#include "schema/tool_runtime.hpp"

using namespace lazycode::schema;

namespace {

template <class T>
T run(asio::io_context &context, asio::awaitable<T> task) {
  std::optional<T> value;
  std::exception_ptr failure;
  asio::co_spawn(
      context, std::move(task),
      [&](std::exception_ptr error, T result) {
        if (error) {
          failure = error;
          return;
        }
        value = std::move(result);
      });
  context.run();
  context.restart();
  if (failure) std::rethrow_exception(failure);
  return std::move(*value);
}

tool::Context context() {
  tool::Context out;
  out.sessionID = "ses_test";
  out.agent = "build";
  out.messageID = "msg_test";
  out.id = "call_test";
  out.progress = [](const tool::Metadata &) {};
  out.tool.call = [](const std::string &, const Json &) -> asio::awaitable<tool::CallResult> {
    co_return tool::CallResult::err(tool::Error{"unexpected nested call", std::nullopt, std::nullopt});
  };
  return out;
}

}  // namespace

TEST_CASE("Tool freeform formats decode and encode", "[tool]") {
  const tool::Freeform text = tool::FreeformText{std::nullopt};
  const tool::Freeform regex = tool::FreeformRegex{"[a-z]+", "command"};
  const tool::Freeform lark = tool::FreeformLark{"start: /.+/", std::nullopt};

  REQUIRE(tool::format(text) == tool::FreeformFormat::text);
  REQUIRE(tool::format(regex) == tool::FreeformFormat::regex);
  REQUIRE(tool::format(lark) == tool::FreeformFormat::lark);

  REQUIRE(encode<tool::Freeform>(text) == Json{{"type", "text"}});
  REQUIRE(encode<tool::Freeform>(regex) == Json{{"type", "regex"}, {"pattern", "[a-z]+"}, {"field", "command"}});
  REQUIRE(decode<tool::Freeform>(Json{{"type", "lark"}, {"grammar", "start: /.+/"}}).value() == lark);
  REQUIRE_FALSE(decode<tool::Freeform>(Json{{"type", "regex"}}).hasValue());
  REQUIRE_FALSE(decode<tool::Freeform>(Json{{"type", "other"}}).hasValue());
}

TEST_CASE("Tool content is a tagged union of text and files", "[tool]") {
  const tool::Content text = tool::TextContent{"hello"};
  const tool::Content file = tool::FileContent{"file:///a.txt", "text/plain", std::nullopt};

  REQUIRE(encode<tool::Content>(text) == Json{{"type", "text"}, {"text", "hello"}});
  REQUIRE(encode<tool::Content>(file) == Json{{"type", "file"}, {"uri", "file:///a.txt"}, {"mime", "text/plain"}});
  REQUIRE(decode<tool::Content>(Json{{"type", "file"}, {"uri", "u"}, {"mime", "m"}, {"name", "n"}}).value() ==
          tool::Content(tool::FileContent{"u", "m", "n"}));
  REQUIRE_FALSE(decode<tool::Content>(Json{{"type", "audio"}}).hasValue());
}

TEST_CASE("Tool errors keep their tags", "[tool]") {
  const tool::RegistrationError registration{"duplicate", "already registered"};
  REQUIRE(encode<tool::RegistrationError>(registration) ==
          Json{{"_tag", "Tool.RegistrationError"}, {"name", "duplicate"}, {"message", "already registered"}});
  REQUIRE(decode<tool::RegistrationError>(encode<tool::RegistrationError>(registration)).value() == registration);
  REQUIRE_FALSE(decode<tool::RegistrationError>(Json{{"_tag", "Tool.Error"}, {"name", "n"}, {"message", "m"}}).hasValue());

  const tool::Error error{"boom", Json(nullptr), tool::Metadata{{"attempt", 2}}};
  REQUIRE(encode<tool::Error>(error) ==
          Json{{"_tag", "Tool.Error"}, {"message", "boom"}, {"error", nullptr}, {"metadata", {{"attempt", 2}}}});
  REQUIRE(decode<tool::Error>(encode<tool::Error>(error)).value() == error);
}

TEST_CASE("Tool value schemas decode and encode through a codec", "[tool]") {
  const tool::ValueSchema schema = tool::ValueSchema::of<tool::Content>();

  const auto decoded = schema.decode(Json{{"type", "text"}, {"text", "hi"}});
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value() == Json{{"type", "text"}, {"text", "hi"}});
  REQUIRE(schema.encode(decoded.value()) == Json{{"type", "text"}, {"text", "hi"}});

  REQUIRE_FALSE(schema.decode(Json{{"type", "nope"}}).hasValue());
}

TEST_CASE("A durable execute runs start then wait", "[tool]") {
  asio::io_context loop;
  std::optional<Json> waitedOn;
  bool cancelled = false;

  tool::DurableOptions phases;
  phases.start = [](const Json &input, const tool::Context &) -> asio::awaitable<lazycode::Result<Json, tool::Error>> {
    co_return lazycode::Result<Json, tool::Error>::ok(Json{{"saved", input}});
  };
  phases.wait = [&](const Json &data, const tool::Context &) -> asio::awaitable<tool::CallResult> {
    waitedOn = data;
    co_return tool::CallResult::ok(tool::Result{});
  };
  phases.cancel = [&](const Json &, const tool::Context &) -> asio::awaitable<lazycode::Result<void, tool::Error>> {
    cancelled = true;
    co_return lazycode::Result<void, tool::Error>::ok();
  };

  const auto handle = tool::durable(phases);
  const auto result = run(loop, handle(Json{{"n", 1}}, context()));

  REQUIRE(result.hasValue());
  REQUIRE(waitedOn == Json{{"saved", Json{{"n", 1}}}});
  REQUIRE_FALSE(cancelled);
}

TEST_CASE("A durable execute cancels started work when wait fails", "[tool]") {
  asio::io_context loop;
  std::optional<Json> cancelledOn;
  const Json data = Json{{"job", "j1"}};

  tool::DurableOptions phases;
  phases.start = [data](const Json &, const tool::Context &) -> asio::awaitable<lazycode::Result<Json, tool::Error>> {
    co_return lazycode::Result<Json, tool::Error>::ok(data);
  };
  phases.wait = [](const Json &, const tool::Context &) -> asio::awaitable<tool::CallResult> {
    co_return tool::CallResult::err(tool::Error{"wait failed", std::nullopt, std::nullopt});
  };
  phases.cancel = [&](const Json &value, const tool::Context &) -> asio::awaitable<lazycode::Result<void, tool::Error>> {
    cancelledOn = value;
    co_return lazycode::Result<void, tool::Error>::ok();
  };

  const auto result = run(loop, tool::durable(phases)(Json::object(), context()));

  REQUIRE_FALSE(result.hasValue());
  REQUIRE(result.error().message == "wait failed");
  REQUIRE(cancelledOn == data);
}

TEST_CASE("A durable execute does not wait or cancel when start fails", "[tool]") {
  asio::io_context loop;
  bool waited = false;
  bool cancelled = false;

  tool::DurableOptions phases;
  phases.start = [](const Json &, const tool::Context &) -> asio::awaitable<lazycode::Result<Json, tool::Error>> {
    co_return lazycode::Result<Json, tool::Error>::err(tool::Error{"start failed", std::nullopt, std::nullopt});
  };
  phases.wait = [&](const Json &, const tool::Context &) -> asio::awaitable<tool::CallResult> {
    waited = true;
    co_return tool::CallResult::ok(tool::Result{});
  };
  phases.cancel = [&](const Json &, const tool::Context &) -> asio::awaitable<lazycode::Result<void, tool::Error>> {
    cancelled = true;
    co_return lazycode::Result<void, tool::Error>::ok();
  };

  const auto result = run(loop, tool::durable(phases)(Json::object(), context()));

  REQUIRE_FALSE(result.hasValue());
  REQUIRE_FALSE(waited);
  REQUIRE_FALSE(cancelled);
}

TEST_CASE("Tool executes carry at most one Code Mode marker", "[tool]") {
  const tool::Execute plain = [](const Json &, const tool::Context &) -> asio::awaitable<tool::CallResult> {
    co_return tool::CallResult::ok(tool::Result{});
  };

  const auto marked = tool::idempotent(plain);
  REQUIRE(tool::isIdempotent(marked));
  REQUIRE_FALSE(tool::durablePhases(marked).has_value());

  tool::DurableOptions phases;
  phases.start = [](const Json &, const tool::Context &) -> asio::awaitable<lazycode::Result<Json, tool::Error>> {
    co_return lazycode::Result<Json, tool::Error>::ok(Json::object());
  };
  phases.wait = [](const Json &, const tool::Context &) -> asio::awaitable<tool::CallResult> {
    co_return tool::CallResult::ok(tool::Result{});
  };
  phases.cancel = [](const Json &, const tool::Context &) -> asio::awaitable<lazycode::Result<void, tool::Error>> {
    co_return lazycode::Result<void, tool::Error>::ok();
  };

  const auto durable = tool::durable(phases);
  REQUIRE(tool::durablePhases(durable).has_value());
  REQUIRE_FALSE(tool::isIdempotent(durable));
  REQUIRE_THROWS_AS(tool::idempotent(durable), std::runtime_error);
}
