#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "schema/location_watcher_policy.hpp"

using namespace lazycode::schema::location_watcher_policy;

TEST_CASE("reads batched registrations and disposals before notifying observers", "[location-watcher-policy]") {
  Policy policy;
  std::vector<std::vector<std::string>> observed;
  auto observer = policy.observe([&](const std::vector<std::string> &ignore) {
    CHECK(policy.current() == ignore);
    observed.push_back(ignore);
  });
  (void)observer;

  policy.batch([&] {
    auto nodeModules = policy.transform([](Policy::Editor &editor) { editor.add({"node_modules"}); });
    (void)nodeModules;
    CHECK(policy.current() == std::vector<std::string>{"node_modules"});
    auto overlay = policy.transform([](Policy::Editor &editor) { editor.add({".git"}); });
    CHECK(policy.current() == std::vector<std::string>{"node_modules", ".git"});
    CHECK(observed.empty());

    overlay.dispose();
    CHECK(policy.current() == std::vector<std::string>{"node_modules"});
    CHECK(observed.empty());
  });

  CHECK(observed == std::vector<std::vector<std::string>>{{"node_modules"}});
}

TEST_CASE("passes the latest policy to later observers after a reentrant registration", "[location-watcher-policy]") {
  Policy policy;
  std::vector<std::vector<std::string>> observed;
  bool reentered = false;
  const auto scoped = policy.observe([&](const std::vector<std::string> &) {
    if (reentered) return;
    reentered = true;
    auto registration = policy.transform([](Policy::Editor &editor) { editor.add({".git"}); });
    CHECK(policy.current() == std::vector<std::string>{"node_modules", ".git"});
    (void)registration;
  });
  const auto observer = policy.observe([&](const std::vector<std::string> &ignore) {
    CHECK(policy.current() == ignore);
    observed.push_back(ignore);
  });
  (void)scoped;
  (void)observer;

  auto nodeModules = policy.transform([](Policy::Editor &editor) { editor.add({"node_modules"}); });
  (void)nodeModules;

  CHECK(policy.current() == std::vector<std::string>{"node_modules", ".git"});
  CHECK(observed == std::vector<std::vector<std::string>>{{"node_modules", ".git"}, {"node_modules", ".git"}});
}
