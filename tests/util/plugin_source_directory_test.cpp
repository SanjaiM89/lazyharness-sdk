#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "util/plugin_source_directory.hpp"

namespace fs = std::filesystem;
using namespace lazycode::util;
using fs_util::DirectoryEntry;

namespace {

void touch(const fs::path &path) {
  fs::create_directories(path.parent_path());
  std::ofstream(path) << "x";
}

}  // namespace

TEST_CASE("plugin source directory lists the supported directory names") {
  CHECK(plugin_source_directory::names ==
        std::array<std::string_view, 2>{"plugin", "plugins"});
}

TEST_CASE("discovers source files, directories and resolving symlinks in sorted order") {
  const fs::path root = fs::temp_directory_path() / ("lazycode-plugin-src-" + std::to_string(::getpid()));
  std::error_code ignored;
  fs::remove_all(root, ignored);

  const fs::path plugin = root / "plugin";
  const fs::path plugins = root / "plugins";
  touch(plugin / "a.ts");
  touch(plugin / "b.js");
  touch(plugin / "c.txt");
  touch(plugin / "upper.TS");
  fs::create_directories(plugin / "nested");
  touch(plugins / "z.ts");
  fs::create_symlink("a.ts", plugin / "link.ts");
  fs::create_symlink("b.js", plugin / "link.txt");
  fs::create_symlink("nested", plugin / "linkdir");
  fs::create_symlink("nested", plugin / "typedir.ts");
  fs::create_symlink("missing.ts", plugin / "dangling.js");

  const fs_util::Service service;
  const auto targets = plugin_source_directory::discover(service, root.string());
  const std::vector<std::string> expected{
      (plugin / "a.ts").string(),
      (plugin / "b.js").string(),
      (plugin / "link.ts").string(),
      (plugin / "linkdir").string(),
      (plugin / "nested").string(),
      (plugin / "typedir.ts").string(),
      (plugins / "z.ts").string(),
  };
  CHECK(targets == expected);

  fs::remove_all(root, ignored);
}

TEST_CASE("treats unreadable plugin directories as empty and filters hook entries") {
  std::vector<std::string> fileChecks;
  std::vector<std::string> dirChecks;
  const fs_util::Service service(fs_util::Hooks{
      .isDir =
          [&](const std::string &path) {
            dirChecks.push_back(path);
            return path == "/root/plugin/linkdir";
          },
      .readDirectoryEntries =
          [](const std::string &path) -> std::vector<DirectoryEntry> {
            if (path == "/root/plugin") {
              return {
                  DirectoryEntry{"a.ts", DirectoryEntry::Type::File},
                  DirectoryEntry{"a.js", DirectoryEntry::Type::File},
                  DirectoryEntry{"skip.txt", DirectoryEntry::Type::File},
                  DirectoryEntry{"dir", DirectoryEntry::Type::Directory},
                  DirectoryEntry{"link.ts", DirectoryEntry::Type::SymbolicLink},
                  DirectoryEntry{"link.txt", DirectoryEntry::Type::SymbolicLink},
                  DirectoryEntry{"linkdir", DirectoryEntry::Type::SymbolicLink},
                  DirectoryEntry{"other", DirectoryEntry::Type::Other},
              };
            }
            throw fs_util::PlatformError("PermissionDenied", "EACCES", "readDirectoryEntries", path);
          },
      .isFile =
          [&](const std::string &path) {
            fileChecks.push_back(path);
            return path == "/root/plugin/link.ts";
          },
  });

  const auto targets = plugin_source_directory::discover(service, "/root");
  CHECK(targets == std::vector<std::string>{"/root/plugin/a.js", "/root/plugin/a.ts", "/root/plugin/dir",
                                            "/root/plugin/link.ts", "/root/plugin/linkdir"});
  CHECK(fileChecks == std::vector<std::string>{"/root/plugin/link.ts"});
  CHECK(dirChecks == std::vector<std::string>{"/root/plugin/link.txt", "/root/plugin/linkdir"});
}

TEST_CASE("returns no targets when both plugin directories fail to list") {
  const fs_util::Service service(fs_util::Hooks{
      .readDirectoryEntries =
          [](const std::string &path) -> std::vector<DirectoryEntry> {
            throw fs_util::PlatformError("NotFound", "ENOENT", "readDirectoryEntries", path);
          },
  });
  CHECK(plugin_source_directory::discover(service, "/missing").empty());
}

TEST_CASE("fs_util service lists directory entries without following symlinks") {
  const fs::path root = fs::temp_directory_path() / ("lazycode-dir-entries-" + std::to_string(::getpid()));
  std::error_code ignored;
  fs::remove_all(root, ignored);
  touch(root / "file.ts");
  fs::create_directories(root / "folder");
  fs::create_symlink("file.ts", root / "link.ts");
  fs::create_symlink("folder", root / "linkdir");

  const fs_util::Service service;
  auto entries = service.readDirectoryEntries(root.string());
  std::sort(entries.begin(), entries.end(),
            [](const DirectoryEntry &a, const DirectoryEntry &b) { return a.name < b.name; });
  CHECK(entries == std::vector<DirectoryEntry>{
                       DirectoryEntry{"file.ts", DirectoryEntry::Type::File},
                       DirectoryEntry{"folder", DirectoryEntry::Type::Directory},
                       DirectoryEntry{"link.ts", DirectoryEntry::Type::SymbolicLink},
                       DirectoryEntry{"linkdir", DirectoryEntry::Type::SymbolicLink},
                   });
  CHECK(service.isFile((root / "file.ts").string()));
  CHECK(service.isFile((root / "link.ts").string()));
  CHECK_FALSE(service.isFile((root / "folder").string()));
  CHECK(service.isDir((root / "linkdir").string()));

  fs::remove_all(root, ignored);
}
