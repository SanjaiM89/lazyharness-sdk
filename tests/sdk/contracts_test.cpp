#include <catch2/catch_test_macros.hpp>

#include <string>
#include <type_traits>

#include "client/contract.hpp"
#include "sdk/contracts.hpp"
#include "sdk/effect/tool.hpp"
#include "sdk/tool.hpp"

TEST_CASE("SDK and client contract barrels map to their ported types", "[sdk][contracts]") {
  using lazycode::schema::tool::Error;
  using lazycode::schema::tool::RegistrationError;

  CHECK(std::string(Error::type) == "Tool.Error");
  CHECK(std::string(RegistrationError::type) == "Tool.RegistrationError");

  lazycode::schema::plugin_promise::ToolContext promiseContext;
  promiseContext.sessionID = "session-1";
  CHECK(promiseContext.sessionID == "session-1");

  lazycode::schema::tool::Context effectContext;
  effectContext.id = "call-1";
  CHECK(effectContext.id == "call-1");

  const lazycode::schema::tool::TextContent text{.text = "hello"};
  CHECK(text.text == "hello");

  const lazycode::schema::location::AbsolutePath path = "/workspace";
  CHECK(path == "/workspace");
  CHECK(std::is_same_v<lazycode::schema::location::AbsolutePath, std::string>);

  const auto api = lazycode::protocol::client::clientApi();
  CHECK_FALSE(api.routes().empty());
  CHECK_FALSE(lazycode::protocol::client::groupNames().empty());
}
