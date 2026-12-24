#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>
#include <variant>
#include <vector>

#include "util/error_summary.hpp"

namespace {

using lazycode::util::error_summary::from;
using lazycode::util::error_summary::ErrorLike;
using lazycode::util::error_summary::Summary;

ErrorLike makeError(std::string name, std::string message) {
  ErrorLike out;
  out.name = std::move(name);
  out.message = std::move(message);
  return out;
}

}  // namespace

TEST_CASE("keeps the message and classification of each error in the cause chain",
          "[core-util][error-summary]") {
  auto root = std::make_shared<ErrorLike>(makeError("Error", "connect ECONNREFUSED 127.0.0.1:443"));
  root->code = "ECONNREFUSED";
  root->errnoValue = -61;
  ErrorLike error = makeError("Error", "Incompatible auth server: does not support dynamic client registration");
  error.cause = root;

  Summary first;
  first.type = "Error";
  first.message = "Incompatible auth server: does not support dynamic client registration";
  Summary second;
  second.type = "Error";
  second.message = "connect ECONNREFUSED 127.0.0.1:443";
  second.code = "ECONNREFUSED";
  second.errnoValue = -61;

  const std::vector<Summary> expected{first, second};
  REQUIRE(from(error) == expected);
  REQUIRE(from(std::make_shared<ErrorLike>(error)) == expected);
}

TEST_CASE("omits the stack and empty messages", "[core-util][error-summary]") {
  const auto summary = from(makeError("Error", ""));
  Summary expected;
  expected.type = "Error";
  REQUIRE(summary == std::vector<Summary>{expected});
}
