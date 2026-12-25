#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <unistd.h>

#include "schema/plugin_gui.hpp"

using namespace lazycode::schema::plugin_gui;

namespace {

Entry fileEntry(const std::string &name) { return Entry{name, false, false, true}; }
Entry dirEntry(const std::string &name) { return Entry{name, false, true, false}; }
Entry linkEntry(const std::string &name) { return Entry{name, true, false, false}; }

struct FakeFs {
  std::map<std::string, std::optional<std::string>> realPaths;
  std::map<std::string, std::vector<Entry>> dirs;
  std::map<std::string, FileInfo> stats;
  std::map<std::string, std::string> files;
  std::vector<std::string> readDirs;
  std::vector<std::string> readFiles;

  void addDir(const std::string &path, std::vector<Entry> entries) {
    dirs[path] = std::move(entries);
    realPaths[path] = path;
  }

  void addFile(const std::string &path, std::string content) {
    stats[path] = FileInfo{false, true, static_cast<std::uint64_t>(content.size())};
    files[path] = std::move(content);
  }

  Hooks hooks() {
    Hooks out;
    out.realPath = [this](const std::string &path) -> std::optional<std::string> {
      const auto found = realPaths.find(path);
      if (found == realPaths.end()) return std::nullopt;
      return found->second;
    };
    out.readDirectory = [this](const std::string &path) -> std::vector<Entry> {
      readDirs.push_back(path);
      const auto found = dirs.find(path);
      if (found == dirs.end()) return {};
      return found->second;
    };
    out.stat = [this](const std::string &path) -> std::optional<FileInfo> {
      const auto found = stats.find(path);
      if (found == stats.end()) return std::nullopt;
      return found->second;
    };
    out.readFile = [this](const std::string &path) -> std::optional<std::string> {
      readFiles.push_back(path);
      const auto found = files.find(path);
      if (found == files.end()) return std::nullopt;
      return found->second;
    };
    return out;
  }
};

}  // namespace

TEST_CASE("GUI file filter keeps mirrored runtime file kinds", "[plugin-gui]") {
  const std::vector<std::string> kept = {
      "plugin.toml",        "index.ts",          "sub/plugin.toml", "a.js",
      "b.jsx",              "c.tsx",             "d.json",          "e.html",
      "f.css",              "g.wgsl",            "icons/logo.svg",  "icons/sub/logo.svg",
      "icons/a/b/logo.svg", ".hidden.ts",        "sub/.eslintrc.js"};
  for (const auto &path : kept) CHECK(isKeptGuiFile(path));

  const std::vector<std::string> skipped = {
      "",                    "README.md",           "notes.txt",
      "types.d.ts",          "plugin.toml.d.ts",    "icons.svg",
      "icons/logo.png",      "icons/logo.SVG",      "icons/a/b/c/logo.svg",
      "node_modules/dep.ts", "target/gen.js",       ".git/config.json",
      "sub/.hidden/x.ts",    "sub/node_modules/x.y", "sub/target/x.ts",
      "icons/a/b/c/d/e.svg", "file"};
  for (const auto &path : skipped) CHECK_FALSE(isKeptGuiFile(path));
}

TEST_CASE("GUI UTF-8 decoding is fatal and strips one leading BOM", "[plugin-gui]") {
  CHECK(decodeUtf8("") == std::string(""));
  CHECK(decodeUtf8("\xEF\xBB\xBF") == std::string(""));
  CHECK(decodeUtf8("\xEF\xBB\xBFhi") == std::string("hi"));
  CHECK(decodeUtf8("\xEF\xBB\xBF\xEF\xBB\xBFhi") == std::string("\xEF\xBB\xBFhi"));
  CHECK(decodeUtf8("h\xEF\xBB\xBF") == std::string("h\xEF\xBB\xBF"));
  CHECK(decodeUtf8(std::string_view("\0x", 2)) == std::string("\0x", 2));
  CHECK(decodeUtf8("\xED\x9F\xBF") == std::string("\xED\x9F\xBF"));      // U+D7FF
  CHECK(decodeUtf8("\xEE\x80\x80") == std::string("\xEE\x80\x80"));      // U+E000
  CHECK(decodeUtf8("\xF4\x8F\xBF\xBF") == std::string("\xF4\x8F\xBF\xBF"));  // U+10FFFF

  const std::vector<std::string> invalid = {
      "\x80",             "\xC0\xAF",         "\xC1\x80",         "\xE0\x80\x80",
      "\xED\xA0\x80",     "\xF0\x80\x80\x80", "\xF4\x90\x80\x80", "\xF5\x80\x80\x80",
      "\xE2\x82",         "\xE2\x28\xA1",     "\xE2\x82\x28",     "\xF0\x9F\x92",
      "\xFE",             "a\xC3"};
  for (const auto &bytes : invalid) CHECK_FALSE(decodeUtf8(bytes).has_value());
}

TEST_CASE("GUI scanner walks kept files recursively and sorts paths", "[plugin-gui]") {
  FakeFs fake;
  fake.addDir("/p", {dirEntry("Sub"), fileEntry("z.js"), fileEntry("plugin.toml"),
                     fileEntry("notes.txt"), dirEntry(".hidden"), dirEntry("node_modules"),
                     dirEntry("target"), dirEntry("icons")});
  fake.addDir("/p/Sub", {fileEntry("b.ts"), fileEntry("a.json")});
  fake.addDir("/p/icons", {fileEntry("logo.svg"), dirEntry("a")});
  fake.addDir("/p/icons/a", {fileEntry("b.svg"), dirEntry("b")});
  fake.addDir("/p/icons/a/b", {fileEntry("c.svg"), dirEntry("c")});
  fake.addDir("/p/icons/a/b/c", {fileEntry("d.svg")});
  fake.addFile("/p/z.js", "z");
  fake.addFile("/p/plugin.toml", "manifest");
  fake.addFile("/p/Sub/b.ts", "b");
  fake.addFile("/p/Sub/a.json", "{}");
  fake.addFile("/p/icons/logo.svg", "<svg/>");
  fake.addFile("/p/icons/a/b.svg", "<svg b/>");
  fake.addFile("/p/icons/a/b/c.svg", "<svg c/>");
  fake.addFile("/p/icons/a/b/c/d.svg", "<svg d/>");

  ReadResult result = readGuiFiles("/p", fake.hooks());
  CHECK_FALSE(result.error.has_value());
  std::vector<std::string> paths;
  for (const auto &file : result.files) paths.push_back(file.path);
  CHECK(paths == std::vector<std::string>{"Sub/a.json", "Sub/b.ts", "icons/a/b.svg", "icons/a/b/c.svg",
                                          "icons/logo.svg", "plugin.toml", "z.js"});
  CHECK(result.files[0].content == "{}");
  CHECK(result.files[2].content == "<svg b/>");
  CHECK(result.files[3].content == "<svg c/>");
  for (const auto &dir : fake.readDirs) {
    CHECK(dir != "/p/.hidden");
    CHECK(dir != "/p/node_modules");
    CHECK(dir != "/p/target");
  }
  CHECK(std::find(fake.readFiles.begin(), fake.readFiles.end(), "/p/notes.txt") == fake.readFiles.end());
}

TEST_CASE("GUI scanner contains symlinks and deduplicates canonical directories", "[plugin-gui]") {
  FakeFs fake;
  fake.addDir("/p", {dirEntry("real"), linkEntry("alias-link"), linkEntry("loop-link"),
                     linkEntry("escape-link"), linkEntry("broken-link"), linkEntry("escape.ts"),
                     linkEntry("linked.ts"), fileEntry("ghost.ts")});
  fake.addDir("/p/real", {fileEntry("a.ts")});
  fake.realPaths["/p/alias-link"] = "/p/real";
  fake.stats["/p/real"] = FileInfo{true, false, 0};
  fake.realPaths["/p/loop-link"] = "/p";
  fake.stats["/p"] = FileInfo{true, false, 0};
  fake.realPaths["/p/escape-link"] = "/outside/dir";
  fake.realPaths["/p/broken-link"] = std::nullopt;
  fake.realPaths["/p/escape.ts"] = "/outside/escape.ts";
  fake.realPaths["/p/linked.ts"] = "/p/real/a.ts";
  fake.stats["/p/real/a.ts"] = FileInfo{false, true, 2};
  fake.files["/p/real/a.ts"] = "ok";

  ReadResult result = readGuiFiles("/p", fake.hooks());
  CHECK_FALSE(result.error.has_value());
  REQUIRE(result.files.size() == 2);
  CHECK(result.files[0].path == "linked.ts");
  CHECK(result.files[0].content == "ok");
  CHECK(result.files[1].path == "real/a.ts");
  CHECK(result.files[1].content == "ok");
  CHECK(std::find(fake.readFiles.begin(), fake.readFiles.end(), "/outside/escape.ts") == fake.readFiles.end());
  CHECK(std::find(fake.stats.begin(), fake.stats.end(), std::pair<std::string, FileInfo>{"/outside/dir", {}}) ==
        fake.stats.end());
}

TEST_CASE("GUI scanner stops descending at the walk depth limit", "[plugin-gui]") {
  FakeFs fake;
  std::string dir = "/p";
  fake.addDir("/p", {fileEntry("root.ts"), dirEntry("d1")});
  fake.addFile("/p/root.ts", "root");
  for (int level = 1; level <= 16; ++level) {
    const std::string current = dir + "/d" + std::to_string(level);
    const std::string fileName = "f" + std::to_string(level) + ".ts";
    fake.addFile(current + "/" + fileName, "level");
    std::vector<Entry> entries = {fileEntry(fileName)};
    if (level < 16) entries.push_back(dirEntry("d" + std::to_string(level + 1)));
    fake.addDir(current, std::move(entries));
    fake.realPaths[current] = current;
    dir = current;
  }

  ReadResult result = readGuiFiles("/p", fake.hooks());
  CHECK_FALSE(result.error.has_value());
  std::vector<std::string> paths;
  for (const auto &file : result.files) paths.push_back(file.path);
  CHECK(paths.size() == 16);
  CHECK(paths.front() == "d1/d2/d3/d4/d5/d6/d7/d8/d9/d10/d11/d12/d13/d14/d15/f15.ts");
  CHECK(paths.back() == "root.ts");
  CHECK(std::find(paths.begin(), paths.end(), "d1/d2/d3/d4/d5/d6/d7/d8/d9/d10/d11/d12/d13/d14/d15/d16/f16.ts") ==
        paths.end());
}

TEST_CASE("GUI scanner reports the 512 file limit error", "[plugin-gui]") {
  auto build = [](int count, FakeFs &fake) {
    std::vector<Entry> entries;
    for (int i = 0; i < count; ++i) {
      char name[32];
      std::snprintf(name, sizeof(name), "f%03d.ts", i);
      entries.push_back(fileEntry(name));
      if (i < 512) fake.addFile(std::string("/p/") + name, "x");
    }
    fake.addDir("/p", std::move(entries));
  };

  FakeFs ok;
  build(512, ok);
  ReadResult result = readGuiFiles("/p", ok.hooks());
  CHECK_FALSE(result.error.has_value());
  CHECK(result.files.size() == 512);

  FakeFs overflow;
  build(513, overflow);
  ReadResult limited = readGuiFiles("/p", overflow.hooks());
  REQUIRE(limited.error.has_value());
  CHECK(*limited.error == "plugin folder exceeds 512 file limit");
  CHECK(limited.files.empty());
}

TEST_CASE("GUI scanner enforces per-file and total size limits", "[plugin-gui]") {
  const std::string tooBig(static_cast<std::size_t>(kMaxFileBytes + 1), 'a');

  {
    FakeFs fake;
    fake.addDir("/p", {fileEntry("big.ts")});
    fake.stats["/p/big.ts"] = FileInfo{false, true, kMaxFileBytes + 1};
    fake.files["/p/big.ts"] = "small";
    ReadResult result = readGuiFiles("/p", fake.hooks());
    REQUIRE(result.error.has_value());
    CHECK(*result.error == "plugin file exceeds 2 MiB limit");
    CHECK(fake.readFiles.empty());
  }

  {
    FakeFs fake;
    fake.addDir("/p", {fileEntry("big.ts")});
    fake.stats["/p/big.ts"] = FileInfo{false, true, 5};
    fake.files["/p/big.ts"] = tooBig;
    ReadResult result = readGuiFiles("/p", fake.hooks());
    REQUIRE(result.error.has_value());
    CHECK(*result.error == "plugin file exceeds 2 MiB limit");
  }

  {
    FakeFs fake;
    fake.addDir("/p", {fileEntry("exact.ts")});
    fake.stats["/p/exact.ts"] = FileInfo{false, true, static_cast<std::uint64_t>(tooBig.size()) - 1};
    fake.files["/p/exact.ts"] = std::string(static_cast<std::size_t>(kMaxFileBytes), 'a');
    ReadResult result = readGuiFiles("/p", fake.hooks());
    CHECK_FALSE(result.error.has_value());
    REQUIRE(result.files.size() == 1);
    CHECK(result.files[0].content.size() == kMaxFileBytes);
  }

  {
    const std::string maxFile(static_cast<std::size_t>(kMaxFileBytes), 'a');
    FakeFs fake;
    std::vector<Entry> entries;
    for (int i = 0; i < 9; ++i) entries.push_back(fileEntry("f" + std::to_string(i) + ".ts"));
    fake.addDir("/p", std::move(entries));
    for (int i = 0; i < 9; ++i) {
      const std::string path = "/p/f" + std::to_string(i) + ".ts";
      fake.stats[path] = FileInfo{false, true, kMaxFileBytes};
      fake.files[path] = maxFile;
    }
    ReadResult result = readGuiFiles("/p", fake.hooks());
    REQUIRE(result.error.has_value());
    CHECK(*result.error == "plugin folder exceeds 16 MiB total size limit");
  }

  {
    const std::string maxFile(static_cast<std::size_t>(kMaxFileBytes), 'a');
    std::string invalid = maxFile;
    invalid[0] = static_cast<char>(0xFF);
    FakeFs fake;
    std::vector<Entry> entries;
    for (int i = 0; i < 8; ++i) entries.push_back(fileEntry("f" + std::to_string(i) + ".ts"));
    entries.push_back(fileEntry("bad.ts"));
    entries.push_back(fileEntry("small.ts"));
    fake.addDir("/p", std::move(entries));
    for (int i = 0; i < 8; ++i) {
      const std::string path = "/p/f" + std::to_string(i) + ".ts";
      fake.stats[path] = FileInfo{false, true, kMaxFileBytes};
      fake.files[path] = maxFile;
    }
    fake.stats["/p/bad.ts"] = FileInfo{false, true, kMaxFileBytes};
    fake.files["/p/bad.ts"] = invalid;
    fake.stats["/p/small.ts"] = FileInfo{false, true, 1};
    fake.files["/p/small.ts"] = "x";
    ReadResult result = readGuiFiles("/p", fake.hooks());
    REQUIRE(result.error.has_value());
    CHECK(*result.error == "plugin folder exceeds 16 MiB total size limit");
  }
}

TEST_CASE("GUI scanner skips unreadable entries and missing roots without errors", "[plugin-gui]") {
  {
    Hooks hooks;
    hooks.realPath = [](const std::string &) -> std::optional<std::string> { throw 1; };
    ReadResult result = readGuiFiles("/missing", hooks);
    CHECK_FALSE(result.error.has_value());
    CHECK(result.files.empty());
  }
  {
    Hooks hooks;
    hooks.realPath = [](const std::string &) -> std::optional<std::string> { return std::string(); };
    ReadResult result = readGuiFiles("/missing", hooks);
    CHECK_FALSE(result.error.has_value());
    CHECK(result.files.empty());
  }
  {
    FakeFs fake;
    fake.addDir("/p", {fileEntry("throw-stat.ts"), fileEntry("throw-read.ts"), fileEntry("ghost.ts"),
                       fileEntry("not-file.ts"), Entry{"other", false, false, false}, dirEntry("throw-dir"),
                       fileEntry("ok.ts")});
    fake.addFile("/p/ok.ts", "ok");
    fake.stats["/p/not-file.ts"] = FileInfo{true, false, 0};
    fake.realPaths["/p/throw-dir"] = std::nullopt;
    Hooks hooks = fake.hooks();
    hooks.stat = [&fake](const std::string &path) -> std::optional<FileInfo> {
      if (path == "/p/throw-stat.ts") throw 1;
      const auto found = fake.stats.find(path);
      if (found == fake.stats.end()) return std::nullopt;
      return found->second;
    };
    hooks.readFile = [&fake](const std::string &path) -> std::optional<std::string> {
      if (path == "/p/throw-read.ts") throw 1;
      const auto found = fake.files.find(path);
      if (found == fake.files.end()) return std::nullopt;
      return found->second;
    };
    ReadResult result = readGuiFiles("/p", hooks);
    CHECK_FALSE(result.error.has_value());
    REQUIRE(result.files.size() == 1);
    CHECK(result.files[0].path == "ok.ts");
  }
  {
    FakeFs fake;
    fake.realPaths["/p"] = "/p";
    fake.dirs["/p"] = {fileEntry("x.ts")};
    Hooks hooks = fake.hooks();
    hooks.readDirectory = [](const std::string &) -> std::vector<Entry> { throw 1; };
    ReadResult result = readGuiFiles("/p", hooks);
    CHECK_FALSE(result.error.has_value());
    CHECK(result.files.empty());
  }
}

TEST_CASE("GUI scanner reads the real filesystem with containment and UTF-8 rules", "[plugin-gui]") {
  namespace fs = std::filesystem;
  const fs::path base = fs::temp_directory_path() /
                        ("lazycode_plugin_gui_" + std::to_string(static_cast<long long>(::getpid())));
  std::error_code error;
  fs::remove_all(base, error);
  fs::create_directories(base / "plugin" / "icons", error);
  fs::create_directories(base / "plugin" / "sub", error);
  fs::create_directories(base / "plugin" / "node_modules", error);
  fs::create_directories(base / "plugin" / ".hidden", error);
  fs::create_directories(base / "outside", error);
  REQUIRE_FALSE(error);

  {
    std::ofstream(base / "plugin" / "plugin.toml") << "id = \"x\"\n";
    std::ofstream(base / "plugin" / "index.ts") << "\xEF\xBB\xBF" "export default 1\n";
    std::ofstream(base / "plugin" / "icons" / "logo.svg") << "<svg/>";
    std::ofstream(base / "plugin" / "sub" / "data.json") << "{}";
    std::ofstream(base / "plugin" / "ignored.txt") << "nope";
    std::ofstream(base / "plugin" / "node_modules" / "dep.ts") << "dep";
    std::ofstream(base / "plugin" / ".hidden" / "hidden.ts") << "hidden";
    std::ofstream(base / "plugin" / "bad.ts") << "\xC0\xAF";
    std::ofstream(base / "outside" / "escape.ts") << "escape";
  }
  fs::create_symlink(base / "plugin" / "sub" / "data.json", base / "plugin" / "linked.json", error);
  REQUIRE_FALSE(error);
  fs::create_symlink(base / "outside" / "escape.ts", base / "plugin" / "escape.ts", error);
  REQUIRE_FALSE(error);
  fs::create_directory_symlink(base / "outside", base / "plugin" / "alias-outside", error);
  REQUIRE_FALSE(error);

  ReadResult result = readGuiFiles((base / "plugin").string());
  fs::remove_all(base, error);

  CHECK_FALSE(result.error.has_value());
  std::vector<std::string> paths;
  for (const auto &file : result.files) paths.push_back(file.path);
  CHECK(paths == std::vector<std::string>{"icons/logo.svg", "index.ts", "linked.json", "plugin.toml",
                                          "sub/data.json"});
  for (const auto &file : result.files) {
    if (file.path == "index.ts") CHECK(file.content == "export default 1\n");
    if (file.path == "sub/data.json") CHECK(file.content == "{}");
    if (file.path == "linked.json") CHECK(file.content == "{}");
  }
}
