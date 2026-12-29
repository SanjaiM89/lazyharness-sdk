#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/kv.hpp"

namespace {

using lazycode::schema::Json;
using namespace lazycode::schema::kv;

struct MemoryBackend {
  std::map<std::string, Record> records;

  Backend backend() {
    return Backend{
        [this](const std::string &key) -> std::optional<Record> {
          auto found = records.find(key);
          if (found == records.end()) return std::nullopt;
          return found->second;
        },
        [this](const Record &record) { records[record.key] = record; },
        [this](const std::string &key) { records.erase(key); },
        [this]() {
          std::vector<Record> rows;
          for (const auto &entry : records) rows.push_back(entry.second);
          return rows;
        },
    };
  }

  void insertRaw(const std::string &key, const std::string &raw) {
    records[key] = Record{key, raw, 0, 0};
  }
};

Json object(std::initializer_list<std::pair<const char *, Json>> fields) {
  Json out = Json::object();
  for (const auto &field : fields) out[field.first] = field.second;
  return out;
}

}  // namespace

TEST_CASE("stores, replaces, and removes JSON values", "[schema][kv]") {
  MemoryBackend memory;
  auto backend = memory.backend();

  CHECK_FALSE(get(backend, "wellknown:sources").has_value());

  set(backend, "wellknown:sources", Json::array({"https://example.com"}), 10);
  CHECK(get(backend, "wellknown:sources") == Json::array({"https://example.com"}));

  set(backend, "wellknown:sources", Json::array({"https://example.com", "https://example.org"}), 20);
  CHECK(get(backend, "wellknown:sources") == Json::array({"https://example.com", "https://example.org"}));
  CHECK(memory.records.at("wellknown:sources").timeCreated == 10);
  CHECK(memory.records.at("wellknown:sources").timeUpdated == 20);

  remove(backend, "wellknown:sources");
  remove(backend, "wellknown:sources");
  CHECK_FALSE(get(backend, "wellknown:sources").has_value());
}

TEST_CASE("treats invalid JSON as a miss without replacing a damaged machine key", "[schema][kv]") {
  MemoryBackend memory;
  auto backend = memory.backend();
  memory.insertRaw("machine.home-key", "{");

  CHECK_FALSE(get(backend, "machine.home-key").has_value());
  CHECK(get(backend, "machine.home-key", Json(nullptr)) == std::optional<Json>(Json(nullptr)));
  CHECK(get(backend, "machine.home-key", Json("fallback")) == std::optional<Json>(Json("fallback")));
  CHECK(memory.records.at("machine.home-key").raw == "{");
}

TEST_CASE("advances past a page of invalid JSON", "[schema][kv]") {
  MemoryBackend memory;
  auto backend = memory.backend();
  memory.insertRaw("bad:a", "{");
  set(backend, "bad:b", Json(false), 1);

  const auto page = scan(backend, ScanOptions{"bad:", std::nullopt, 1});
  CHECK(page.entries.empty());
  CHECK(page.next == std::optional<std::string>("bad:a"));

  const auto next = scan(backend, ScanOptions{"bad:", page.next, std::nullopt});
  REQUIRE(next.entries.size() == 1);
  CHECK(next.entries[0].key == "bad:b");
  CHECK(next.entries[0].value == Json(false));
  CHECK_FALSE(next.next.has_value());
}

TEST_CASE("scans prefixes in deterministic pages", "[schema][kv]") {
  MemoryBackend memory;
  auto backend = memory.backend();
  const std::string prefix = "scan:%_:/雪/";
  set(backend, prefix + "beta", object({{"order", 2}}), 1);
  set(backend, prefix + "alpha", object({{"order", 1}}), 1);
  set(backend, prefix + "éclair", object({{"order", 3}}), 1);
  set(backend, "scan:other", object({{"order", 0}}), 1);

  const auto first = scan(backend, ScanOptions{prefix, std::nullopt, 2});
  REQUIRE(first.entries.size() == 2);
  CHECK(first.entries[0].key == prefix + "alpha");
  CHECK(first.entries[0].value == object({{"order", 1}}));
  CHECK(first.entries[1].key == prefix + "beta");
  CHECK(first.entries[1].value == object({{"order", 2}}));
  CHECK(first.next == std::optional<std::string>(prefix + "beta"));

  const auto second = scan(backend, ScanOptions{prefix, first.next, 2});
  REQUIRE(second.entries.size() == 1);
  CHECK(second.entries[0].key == prefix + "éclair");
  CHECK(second.entries[0].value == object({{"order", 3}}));
  CHECK_FALSE(second.next.has_value());

  const auto none = scan(backend, ScanOptions{prefix + "%_", std::nullopt, std::nullopt});
  CHECK(none.entries.empty());
}

TEST_CASE("scans every entry under a prefix across pages", "[schema][kv]") {
  MemoryBackend memory;
  auto backend = memory.backend();
  const std::string prefix = "scan:all/";
  for (const std::string key : {"delta", "alpha", "charlie", "bravo"}) {
    set(backend, prefix + key, object({{"key", key}}), 1);
  }
  set(backend, "scan:elsewhere", object({{"key", "elsewhere"}}), 1);

  const auto all = scanAll(backend, prefix, 2);
  REQUIRE(all.size() == 4);
  CHECK(all[0] == Entry{prefix + "alpha", object({{"key", "alpha"}})});
  CHECK(all[1] == Entry{prefix + "bravo", object({{"key", "bravo"}})});
  CHECK(all[2] == Entry{prefix + "charlie", object({{"key", "charlie"}})});
  CHECK(all[3] == Entry{prefix + "delta", object({{"key", "delta"}})});

  CHECK(scanAll(backend, "scan:none/").empty());

  set(backend, "", object({{"key", "root"}}), 1);
  const auto rooted = scanAll(backend, "", 1);
  REQUIRE(rooted.size() == 6);
  CHECK(rooted[0] == Entry{"", object({{"key", "root"}})});
  CHECK(rooted[1] == Entry{prefix + "alpha", object({{"key", "alpha"}})});
  CHECK(rooted[5] == Entry{"scan:elsewhere", object({{"key", "elsewhere"}})});
}

TEST_CASE("gives a lease up only while it is ours", "[schema][kv]") {
  MemoryBackend memory;
  auto backend = memory.backend();
  auto makeLease = [&](const std::string &owner) {
    return lease::LeaderLease(backend, lease::Options{"test:lease", owner, 60000});
  };
  auto a = makeLease("a");
  auto b = makeLease("b");

  CHECK(a.claim(1000));
  CHECK(memory.records.at("test:lease").timeCreated == 1000);
  CHECK(a.claim(2000));
  CHECK(memory.records.at("test:lease").timeCreated == 1000);
  CHECK(memory.records.at("test:lease").timeUpdated == 2000);
  CHECK_FALSE(b.claim(2000));
  CHECK(b.claim(62001));
  a.release();
  CHECK(b.claim(62002));
  b.release();
  CHECK(a.claim(62003));

  // Releasing after another owner has claimed leaves the current lease alone.
  auto c = makeLease("c");
  CHECK_FALSE(c.claim(62004));
  c.release();
  CHECK(memory.records.count("test:lease") == 1);
  CHECK(a.claim(62005));
}

TEST_CASE("defaults, normalizes, and caps scan limits", "[schema][kv]") {
  MemoryBackend memory;
  auto backend = memory.backend();
  const std::string prefix = "scan:limits/";
  for (int index = 0; index < 1001; ++index) {
    std::string suffix = std::to_string(index);
    suffix.insert(0, 4 - suffix.size(), '0');
    const std::string key = prefix + suffix;
    set(backend, key, key, 0);
  }

  const auto defaultPage = scan(backend, ScanOptions{prefix, std::nullopt, std::nullopt});
  CHECK(defaultPage.entries.size() == 100);
  CHECK(defaultPage.next == std::optional<std::string>(prefix + "0099"));

  const auto cappedPage = scan(backend, ScanOptions{prefix, std::nullopt, 10000.0});
  CHECK(cappedPage.entries.size() == 1000);
  CHECK(cappedPage.next == std::optional<std::string>(prefix + "0999"));

  CHECK(scan(backend, ScanOptions{prefix, std::nullopt, 2.9}).entries.size() == 2);
  CHECK(scan(backend, ScanOptions{prefix, std::nullopt, 0.0}).entries.size() == 1);
  CHECK(scan(backend, ScanOptions{prefix, std::nullopt, -10.0}).entries.size() == 1);
  CHECK(scan(backend, ScanOptions{prefix, std::nullopt, std::numeric_limits<double>::quiet_NaN()}).entries.size() ==
        100);
}

TEST_CASE("prefixEnd advances the last code point below the maximum", "[schema][kv]") {
  CHECK(prefixEnd("") == std::nullopt);
  CHECK(prefixEnd("abc") == std::optional<std::string>("abd"));
  CHECK(prefixEnd("ab\xf4\x8f\xbf\xbf") == std::optional<std::string>("ac"));
  CHECK(prefixEnd("a\xf4\x8f\xbf\xbf") == std::optional<std::string>("b"));
  CHECK(prefixEnd("\xf4\x8f\xbf\xbf") == std::nullopt);
  CHECK(prefixEnd("scan:all/") == std::optional<std::string>("scan:all0"));
  // The last code point is what advances; trailing maximum code points are dropped.
  CHECK(prefixEnd("a\xf4\x8f\xbf\xbf\xf4\x8f\xbf\xbf") == std::optional<std::string>("b"));
}
