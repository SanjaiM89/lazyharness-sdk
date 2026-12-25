#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "schema/config/entry_observer.hpp"

using lazycode::schema::config::Directory;
using lazycode::schema::config::Document;
using lazycode::schema::config::Entry;
using lazycode::schema::config::entry_observer::isDirectorySource;

namespace {

Entry directory(std::string path) { return Entry{Directory{std::move(path)}}; }

Entry document() { return Entry{Document{}}; }

}  // namespace

TEST_CASE("config entry observer directory source matches under config directories", "[config-entry-observer]") {
  // Files at or under `<entry.path>/<name>` match for any listed name.
  const std::vector<Entry> entries = {document(), directory("/home/user/.config/opencode")};
  CHECK(isDirectorySource(entries, "/home/user/.config/opencode/plugins/a.ts", {"plugins", "themes"}));
  CHECK(isDirectorySource(entries, "/home/user/.config/opencode/themes/dark.json", {"plugins", "themes"}));
  CHECK(isDirectorySource(entries, "/home/user/.config/opencode/plugins", {"plugins"}));
  CHECK(isDirectorySource(entries, "/home/user/.config/opencode/plugins/sub/dir/file", {"plugins"}));

  // Sibling prefixes and unrelated roots do not match.
  CHECK_FALSE(isDirectorySource(entries, "/home/user/.config/opencode/plugins2/a.ts", {"plugins"}));
  CHECK_FALSE(isDirectorySource(entries, "/home/user/.config/opencode/plugin/a.ts", {"plugins"}));
  CHECK_FALSE(isDirectorySource(entries, "/home/user/.config/opencode/a.ts", {"plugins"}));
  CHECK_FALSE(isDirectorySource(entries, "/home/user/.config/other/plugins/a.ts", {"plugins"}));
  // A document entry never matches even at its own path.
  CHECK_FALSE(isDirectorySource({document()}, "/home/user/.config/opencode/plugins/a.ts", {"plugins"}));
  // No names means no matches.
  CHECK_FALSE(isDirectorySource(entries, "/home/user/.config/opencode/plugins/a.ts", {}));
  CHECK_FALSE(isDirectorySource({}, "/home/user/.config/opencode/plugins/a.ts", {"plugins"}));

  // Multiple entries are checked in order; the first matching directory wins.
  const std::vector<Entry> multiple = {directory("/one"), directory("/two")};
  CHECK(isDirectorySource(multiple, "/two/plugins/x", {"plugins"}));
  CHECK(isDirectorySource(multiple, "/one/plugins/x", {"plugins"}));

  // Trailing slashes and relative paths are normalized.
  CHECK(isDirectorySource({directory("/config/")}, "/config/plugins/a.ts", {"plugins"}));
  CHECK(isDirectorySource({directory("config")}, "config/plugins/a.ts", {"plugins"}));
  CHECK_FALSE(isDirectorySource({directory("config")}, "config2/plugins/a.ts", {"plugins"}));
  CHECK(isDirectorySource({directory("a/b")}, "a/b/c/a.ts", {"c"}));

  // A root directory joins directly.
  CHECK(isDirectorySource({directory("/")}, "/plugins/a.ts", {"plugins"}));
  CHECK_FALSE(isDirectorySource({directory("/")}, "plugins/a.ts", {"plugins"}));
}
