#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <optional>
#include <string>

#include "util/client_tls.hpp"

using namespace lazycode::util::client_tls;

TEST_CASE("client tls senders select runtime behavior and node agent cache", "[client-tls]") {
  const Tls plain{"cert-pem", "key-pem", std::nullopt};
  const Tls encrypted{"cert-pem", "key-pem", std::string("secret")};

  CHECK(cacheKey(plain) == R"(["cert-pem","key-pem",null])");
  CHECK(cacheKey(encrypted) == R"(["cert-pem","key-pem","secret"])");
  CHECK(cacheKey(Tls{"c", "k", std::string("")}) == R"(["c","k",""])");

  int created = 0;
  NodeAgents agents([&](const Tls &tls) {
    ++created;
    return std::make_shared<Agent>(tls);
  });

  const auto first = nodeSender(plain, agents);
  const auto second = nodeSender(plain, agents);
  REQUIRE(first.has_value());
  REQUIRE(second.has_value());
  REQUIRE(created == 1);
  REQUIRE(first->dispatcher.has_value());
  REQUIRE(second->dispatcher.has_value());
  CHECK(*first->dispatcher == *second->dispatcher);
  CHECK(first->fetch == Fetch::NodeUndici);
  CHECK_FALSE(first->tls.has_value());
  CHECK(agents.size() == 1);

  const auto other = nodeSender(encrypted, agents);
  REQUIRE(other.has_value());
  REQUIRE(other->dispatcher.has_value());
  CHECK(*other->dispatcher != *first->dispatcher);
  CHECK(created == 2);
  CHECK(agents.size() == 2);

  auto defaultFactory = NodeAgents();
  const auto made = defaultFactory.sender(plain);
  REQUIRE(made.dispatcher.has_value());
  CHECK(std::static_pointer_cast<Agent>(*made.dispatcher)->tls == plain);

  const auto bun = bunSender(encrypted);
  REQUIRE(bun.has_value());
  CHECK(bun->fetch == Fetch::BunGlobal);
  CHECK_FALSE(bun->dispatcher.has_value());
  CHECK(bun->tls == encrypted);

  CHECK_FALSE(workerdSender(encrypted).has_value());
  CHECK(sender(Runtime::Workerd, encrypted).has_value() == false);
  CHECK(sender(Runtime::Bun, plain)->fetch == Fetch::BunGlobal);
  CHECK(sender(Runtime::Node, plain, &agents)->dispatcher.has_value());
}
