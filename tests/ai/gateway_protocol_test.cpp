#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/protocols/utils/gateway_protocol.hpp"
#include "ai/route/protocol.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/options.hpp"
#include "support/awaitable.hpp"

namespace {

namespace ais = lazycode::ai::schema;
namespace proto = lazycode::ai::route::protocol;
namespace gw = lazycode::ai::protocols::utils::gateway_protocol;
using Json = lazycode::schema::Json;

struct FakeModel {};
using Request = ais::LLMRequest<FakeModel>;
using Protocol = proto::Protocol<Json, std::string, Json, int, Request>;
using BodyEffect = proto::Effect<Json>;
using StepEffect = proto::Effect<std::pair<int, std::vector<ais::StreamEvent>>>;
using HaltEffect = proto::Effect<std::vector<ais::StreamEvent>>;
using PrepareEffect = asio::awaitable<lazycode::Result<gw::Prepared<Request>, ais::AIError>>;

ais::AIError testError(std::string message) {
  ais::InvalidOutput reason;
  reason.route = "test";
  reason.message = std::move(message);
  return ais::AIError{reason, std::nullopt};
}

ais::Finish finishEvent(std::optional<Json> native = std::nullopt) {
  ais::Finish event;
  event.reason = ais::FinishReason::stop;
  event.native = std::move(native);
  return event;
}

Protocol baseProtocol() {
  Protocol protocol;
  protocol.id = "inner";
  protocol.nativeKeys = {"innerKey"};
  protocol.body.from = [](const Request &) -> BodyEffect {
    co_return lazycode::Result<Json, ais::AIError>::ok(Json{{"a", 1}, {"b", Json{{"x", 1}}}});
  };
  protocol.stream.event = [](const std::string &frame) {
    return lazycode::Result<Json, ais::AIError>::ok(Json::parse(frame));
  };
  protocol.stream.initial = [](const Request &) { return 3; };
  protocol.stream.step = [](int state, const Json &event) -> StepEffect {
    std::vector<ais::StreamEvent> events;
    if (event.contains("finish")) {
      events.push_back(ais::stream_event::finish(finishEvent()));
    }
    if (event.contains("nativeFinish")) {
      events.push_back(ais::stream_event::finish(finishEvent(std::optional<Json>(Json{{"provider", "x"}}))));
    }
    co_return lazycode::Result<std::pair<int, std::vector<ais::StreamEvent>>, ais::AIError>::ok(
        {state + 1, std::move(events)});
  };
  protocol.stream.terminal = [](const Json &event) { return event.contains("done"); };
  return proto::make(protocol);
}

gw::Input<Request> inputWith(std::function<PrepareEffect(const Request &)> prepare) {
  gw::Input<Request> input;
  input.id = "gateway-anthropic";
  input.nativeKeys = {"providerOptions"};
  input.prepare = [prepare = std::move(prepare)](const Request &request) -> PrepareEffect {
    auto outcome = co_await prepare(request);
    co_return outcome;
  };
  return input;
}

Request requestOf(int marker) {
  Request request;
  request.includeRaw = marker != 0;
  return request;
}

}  // namespace

TEST_CASE("gatewayProtocol derives the body and appends gateway keys", "[gateway-protocol]") {
  bool preparedSeen = false;
  auto base = baseProtocol();
  lazycode::ai::ToolUpdateEncoding updates;
  updates.kinds = {"add", "remove"};
  base.toolUpdates = std::move(updates);
  base.supportsEffortUpdates = [](const Request &) { return true; };
  base.asyncTools = true;
  base.namespaces = true;
  base.sanitizer = ais::LanguageModelSanitizerCompatibility::moonshot;

  const Request original = requestOf(7);
  Request preparedRequest = original;
  preparedRequest.messages.push_back(ais::UserMessage{});

  auto wrapped = gw::gatewayProtocol(
      base, inputWith([&](const Request &request) -> PrepareEffect {
        preparedSeen = request.includeRaw;
        co_return lazycode::Result<gw::Prepared<Request>, ais::AIError>::ok(
            gw::Prepared<Request>{preparedRequest, Json{{"b", Json{{"y", 2}}}, {"c", 3}}});
      }));

  REQUIRE(wrapped.id == "gateway-anthropic");
  REQUIRE(wrapped.nativeKeys == std::vector<std::string>{"innerKey", "providerOptions"});
  REQUIRE(wrapped.toolUpdates.has_value());
  REQUIRE(wrapped.toolUpdates->kinds == std::vector<lazycode::ai::ToolUpdate>{"add", "remove"});
  REQUIRE(wrapped.supportsEffortUpdates(original));
  REQUIRE(wrapped.asyncTools);
  REQUIRE(wrapped.namespaces);
  REQUIRE(wrapped.sanitizer == ais::LanguageModelSanitizerCompatibility::moonshot);

  const auto body = runAwaitable(wrapped.body.from(original));
  REQUIRE(body);
  REQUIRE(preparedSeen);
  // Shallow spread: gateway `b` replaces the inner object rather than merging it.
  REQUIRE(body.value() == Json{{"a", 1}, {"b", Json{{"y", 2}}}, {"c", 3}});
}

TEST_CASE("gatewayProtocol propagates prepare and base failures", "[gateway-protocol]") {
  auto base = baseProtocol();
  auto failedPrepare = gw::gatewayProtocol(base, inputWith([](const Request &) -> PrepareEffect {
                                             co_return lazycode::Result<gw::Prepared<Request>, ais::AIError>::err(
                                                 testError("prepare failed"));
                                           }));
  const auto first = runAwaitable(failedPrepare.body.from(requestOf(1)));
  REQUIRE(!first);
  REQUIRE(first.error().message() == "prepare failed");

  auto failingBase = base;
  failingBase.body.from = [](const Request &) -> BodyEffect {
    co_return lazycode::Result<Json, ais::AIError>::err(testError("base failed"));
  };
  failingBase.body.raw = failingBase.body.from;
  auto wrapped = gw::gatewayProtocol(
      failingBase, inputWith([](const Request &) -> PrepareEffect {
        co_return lazycode::Result<gw::Prepared<Request>, ais::AIError>::ok(
            gw::Prepared<Request>{Request{}, Json{{"unused", true}}});
      }));
  const auto second = runAwaitable(wrapped.body.from(requestOf(1)));
  REQUIRE(!second);
  REQUIRE(second.error().message() == "base failed");
}

TEST_CASE("gatewayProtocol merges gateway metadata from all frame shapes", "[gateway-protocol]") {
  auto base = baseProtocol();
  auto wrapped = gw::gatewayProtocol(
      base, inputWith([](const Request &) -> PrepareEffect {
        co_return lazycode::Result<gw::Prepared<Request>, ais::AIError>::ok(
            gw::Prepared<Request>{Request{}, Json::object()});
      }));

  auto state = wrapped.stream.initial(requestOf(0));
  REQUIRE(state.inner == 3);
  REQUIRE(!state.gateway);

  const auto step = [&](Json event) {
    auto outcome = runAwaitable(wrapped.stream.step(state, event));
    REQUIRE(outcome);
    state = std::move(outcome.value().first);
    return outcome.value().second;
  };

  step(Json{{"provider_metadata", Json{{"gateway", Json{{"a", Json{{"x", 1}}}, {"top", 1}}}}}});
  REQUIRE(state.gateway == Json{{"a", Json{{"x", 1}}}, {"top", 1}});

  // A nested response holder deep-merges into the previous value.
  step(Json{{"response", Json{{"provider_metadata", Json{{"gateway", Json{{"a", Json{{"y", 2}}}}}}}}}});
  REQUIRE(state.gateway == Json{{"a", Json{{"x", 1}, {"y", 2}}}, {"top", 1}});

  // Choices merge in order, with later choices winning; malformed deltas are ignored.
  step(Json{{"choices", Json::array({
                Json{{"delta", Json{{"provider_metadata", Json{{"gateway", Json{{"order", "first"}}}}}}}},
                Json{{"delta", Json{{"provider_metadata", Json{{"gateway", Json{{"order", "second"}, {"n", 2}}}}}}}},
                Json{{"delta", "not-an-object"}},
                Json{{"delta", Json{{"provider_metadata", "invalid"}}}},
            })}});
  REQUIRE(state.gateway == Json{{"a", Json{{"x", 1}, {"y", 2}}}, {"top", 1}, {"order", "second"}, {"n", 2}});

  // Malformed providers contribute nothing, and malformed choice entries drop the whole choices value.
  step(Json{{"provider_metadata", Json{{"gateway", "not-object"}}},
            {"response", "not-object"},
            {"choices", Json::array({Json{{"delta", Json{{"provider_metadata", Json{{"gateway", Json{{"bad", true}}}}}}}},
                                     "not-an-object"})}});
  REQUIRE(state.gateway == Json{{"a", Json{{"x", 1}, {"y", 2}}}, {"top", 1}, {"order", "second"}, {"n", 2}});

  // A non-object frame leaves the accumulated metadata untouched.
  step("ignored");
  REQUIRE(state.gateway == Json{{"a", Json{{"x", 1}, {"y", 2}}}, {"top", 1}, {"order", "second"}, {"n", 2}});
}

TEST_CASE("gatewayProtocol attaches metadata to finish events only", "[gateway-protocol]") {
  auto base = baseProtocol();
  auto wrapped = gw::gatewayProtocol(
      base, inputWith([](const Request &) -> PrepareEffect {
        co_return lazycode::Result<gw::Prepared<Request>, ais::AIError>::ok(
            gw::Prepared<Request>{Request{}, Json::object()});
      }));

  auto state = wrapped.stream.initial(requestOf(0));
  auto metadataFrame = Json{{"provider_metadata", Json{{"gateway", Json{{"trace", "abc"}}}}}};
  auto outcome = runAwaitable(wrapped.stream.step(state, metadataFrame));
  REQUIRE(outcome);
  state = std::move(outcome.value().first);

  // No finish event: metadata is tracked but not attached.
  const auto noFinish = runAwaitable(wrapped.stream.step(state, "plain"));
  REQUIRE(noFinish);
  REQUIRE(noFinish.value().second.empty());
  state = std::move(noFinish.value().first);

  // A finish with existing native metadata gains the gateway key beside it.
  const auto withNative = runAwaitable(wrapped.stream.step(state, Json{{"nativeFinish", true}}));
  REQUIRE(withNative);
  REQUIRE(withNative.value().second.size() == 1);
  const auto &finish = std::get<ais::Finish>(withNative.value().second[0]);
  REQUIRE(finish.native == Json{{"provider", "x"}, {"gateway", Json{{"trace", "abc"}}}});
  state = std::move(withNative.value().first);

  // A finish without native metadata gets a native object holding gateway.
  const auto bare = runAwaitable(wrapped.stream.step(state, Json{{"finish", true}}));
  REQUIRE(bare);
  const auto &bareFinish = std::get<ais::Finish>(bare.value().second[0]);
  REQUIRE(bareFinish.native == Json{{"gateway", Json{{"trace", "abc"}}}});

  // Without any gateway metadata, finish native metadata is untouched.
  auto fresh = wrapped.stream.initial(requestOf(0));
  const auto untouched = runAwaitable(wrapped.stream.step(fresh, Json{{"nativeFinish", true}}));
  REQUIRE(untouched);
  const auto &untouchedFinish = std::get<ais::Finish>(untouched.value().second[0]);
  REQUIRE(untouchedFinish.native == Json{{"provider", "x"}});
}

TEST_CASE("gatewayProtocol wraps onHalt and forwards event and terminal", "[gateway-protocol]") {
  auto base = baseProtocol();
  bool haltCalled = false;
  base.stream.onHalt = [&haltCalled](int state) -> HaltEffect {
    haltCalled = true;
    std::vector<ais::StreamEvent> events;
    events.push_back(ais::stream_event::finish(finishEvent(std::optional<Json>(Json{{"provider", "x"}}))));
    (void)state;
    co_return lazycode::Result<std::vector<ais::StreamEvent>, ais::AIError>::ok(std::move(events));
  };
  auto wrapped = gw::gatewayProtocol(
      base, inputWith([](const Request &) -> PrepareEffect {
        co_return lazycode::Result<gw::Prepared<Request>, ais::AIError>::ok(
            gw::Prepared<Request>{Request{}, Json::object()});
      }));

  // event and terminal forward to the inner protocol.
  const auto decoded = wrapped.stream.event(R"({"type":"ping"})");
  REQUIRE(decoded);
  REQUIRE(decoded.value() == Json{{"type", "ping"}});
  REQUIRE(wrapped.stream.terminal(Json{{"done", true}}));
  REQUIRE(!wrapped.stream.terminal(Json::object()));

  auto state = wrapped.stream.initial(requestOf(0));
  auto stepped = runAwaitable(wrapped.stream.step(
      state, Json{{"provider_metadata", Json{{"gateway", Json{{"trace", "halted"}}}}}}));
  REQUIRE(stepped);
  state = std::move(stepped.value().first);
  REQUIRE(state.inner == 4);

  const auto halting = runAwaitable(wrapped.stream.onHalt(state));
  REQUIRE(halting);
  REQUIRE(haltCalled);
  const auto &finish = std::get<ais::Finish>(halting.value()[0]);
  REQUIRE(finish.native == Json{{"provider", "x"}, {"gateway", Json{{"trace", "halted"}}}});

  // An inner protocol without onHalt leaves the wrapper without one.
  auto noHalt = baseProtocol();
  auto wrappedNoHalt = gw::gatewayProtocol(
      noHalt, inputWith([](const Request &) -> PrepareEffect {
        co_return lazycode::Result<gw::Prepared<Request>, ais::AIError>::ok(
            gw::Prepared<Request>{Request{}, Json::object()});
      }));
  REQUIRE(!static_cast<bool>(wrappedNoHalt.stream.onHalt));
}
