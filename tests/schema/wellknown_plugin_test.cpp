#include <catch2/catch_test_macros.hpp>

#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include "schema/wellknown_plugin.hpp"

using namespace lazycode::schema::wellknown_plugin;

namespace {

struct RecordingEditor {
  std::map<std::string, Integration> integrations;
  std::vector<std::string> order;
  std::vector<MethodUpdate> methods;

  Editor editor() {
    return Editor{
        [this](const std::string &integrationID, const std::function<void(Integration &)> &update) {
          order.push_back("update:" + integrationID);
          integrations.try_emplace(integrationID, Integration{"Initial " + integrationID});
          update(integrations.at(integrationID));
        },
        [this](const MethodUpdate &update) {
          order.push_back("method:" + update.integrationID + ":" + update.method.id);
          methods.push_back(update);
        },
    };
  }
};

}  // namespace

TEST_CASE("wellknown plugin names integrations by origin hostname and inserts login command methods",
          "[wellknown-plugin]") {
  const std::vector<Entry> entries = {
      Entry{"https://Auth.Example.COM:8443/some/path", "https://Auth.Example.COM:8443",
            Auth{{"login", "--browser"}, "TOKEN"}},
      Entry{"https://plain.example.com", "https://plain.example.com", std::nullopt},
      Entry{"https://[::1]:9000", "https://[::1]:9000", Auth{{"login"}, "API_KEY"}},
  };

  RecordingEditor recording;
  Editor editor = recording.editor();
  const std::vector<std::string> updated = apply(entries, editor);

  CHECK(updated == std::vector<std::string>{"https://Auth.Example.COM:8443", "https://[::1]:9000"});
  CHECK(recording.order ==
        std::vector<std::string>{"update:https://Auth.Example.COM:8443", "method:https://Auth.Example.COM:8443:login",
                                 "update:https://[::1]:9000", "method:https://[::1]:9000:login"});
  CHECK(recording.integrations.at("https://Auth.Example.COM:8443").name == "auth.example.com");
  CHECK(recording.integrations.at("https://[::1]:9000").name == "[::1]");
  CHECK(recording.integrations.find("https://plain.example.com") == recording.integrations.end());

  REQUIRE(recording.methods.size() == 2);
  CHECK(recording.methods[0].method == Method{"login", "command", "Log in", {"login", "--browser"}});
  CHECK(recording.methods[1].method == Method{"login", "command", "Log in", {"login"}});
}

TEST_CASE("wellknown plugin hostname parsing matches URL hostname rules", "[wellknown-plugin]") {
  CHECK(originHostname("https://example.com/") == "example.com");
  CHECK(originHostname("http://user@example.com:8080/path") == "example.com");
  CHECK(originHostname("https://127.0.0.1") == "127.0.0.1");
  CHECK_THROWS_AS(originHostname("example.com"), std::invalid_argument);
  CHECK_THROWS_AS(originHostname("https://"), std::invalid_argument);
}
