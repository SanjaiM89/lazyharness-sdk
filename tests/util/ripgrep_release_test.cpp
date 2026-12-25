#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>
#include <vector>

#include "util/ripgrep_release.hpp"

using lazycode::util::ripgrep_release::Extraction;
using lazycode::util::ripgrep_release::PlatformConfig;
using lazycode::util::ripgrep_release::VERSION;
using lazycode::util::ripgrep_release::extraction;
using lazycode::util::ripgrep_release::platform;
using lazycode::util::ripgrep_release::platforms;

namespace {

void checkPlatform(std::string_view key, const PlatformConfig &expected) {
  const PlatformConfig *found = platform(key);
  REQUIRE(found != nullptr);
  CHECK(*found == expected);
}

}  // namespace

TEST_CASE("Ripgrep release constants match the pinned 16.0.0 assets", "[ripgrep-release]") {
  CHECK(VERSION == "16.0.0");
  REQUIRE(platforms().size() == 8);
  checkPlatform("arm64-darwin",
                {"aarch64-apple-darwin", "tar.gz",
                 "5a145656d5067144001bfce6648767fd3254599aa736f1ffdb7fb907760b8ca1"});
  checkPlatform("arm64-linux",
                {"aarch64-unknown-linux-gnu", "tar.gz",
                 "0b0bddcfaf42be1f3c56bf929d70defd1a2d96f2577aecbd7029a3734ddb4740"});
  checkPlatform("arm64-linux-musl",
                {"aarch64-unknown-linux-musl", "tar.gz",
                 "374f1886be881e8e8683d7107278f7af1b6017fda75eb97de71f5783f42b0110"});
  checkPlatform("x64-darwin",
                {"x86_64-apple-darwin", "tar.gz",
                 "aa9183b0e0bfac03c5818895ad18b75001c402d230063898abfe5a58cd413caa"});
  checkPlatform("x64-linux",
                {"x86_64-unknown-linux-musl", "tar.gz",
                 "54268ab4643c00a290a29b0086066d64b3f56236dd805ec64629a86f9bd29fd0"});
  checkPlatform("arm64-win32",
                {"aarch64-pc-windows-msvc", "zip",
                 "3302ede09745d33ca2b287bf3c6434c54cb35c3b408a7d3a265939961add5a1a"});
  checkPlatform("ia32-win32",
                {"i686-pc-windows-msvc", "zip",
                 "13516d80b8851949e5929b27accfa07b5df2228791f93f8422a6c7a25b7b2980"});
  checkPlatform("x64-win32",
                {"x86_64-pc-windows-msvc", "zip",
                 "f418ae83e63046a94a7b5f3a44bf3a169f66e689164856ecee02547131c73931"});
  CHECK(platform("unknown") == nullptr);
}

TEST_CASE("Ripgrep release extraction selects commands per platform and archive type", "[ripgrep-release]") {
  CHECK(extraction("/tmp/ripgrep.tar.gz", "/tmp/dir", "tar.gz") ==
        Extraction{"tar", {"-xzf", "/tmp/ripgrep.tar.gz", "-C", "/tmp/dir"}});
  CHECK(extraction("/tmp/ripgrep.zip", "/tmp/dir", "zip") ==
        Extraction{"unzip", {"-oq", "/tmp/ripgrep.zip", "-d", "/tmp/dir"}});
  // Non-Windows branches ignore the archive extension for tar fallback and keep arguments untouched.
  CHECK(extraction("relative/archive", "other dir", "other") ==
        Extraction{"tar", {"-xzf", "relative/archive", "-C", "other dir"}});
}

TEST_CASE("Ripgrep release Windows extraction uses System32 bsdtar and relative archive", "[ripgrep-release]") {
  CHECK(extraction("C:\\tmp\\rip\\ripgrep.zip", "C:\\tmp\\rip", "zip", true, "C:\\Windows") ==
        Extraction{"C:\\Windows\\System32\\tar.exe", {"-xf", "ripgrep.zip"}});
  CHECK(extraction("C:\\tmp\\ripgrep.zip", "C:\\tmp\\dir", "zip", true, "D:\\WinRoot\\") ==
        Extraction{"D:\\WinRoot\\System32\\tar.exe", {"-xf", "..\\ripgrep.zip"}});
  CHECK(extraction("C:\\tmp\\ripgrep.tar.gz", "C:\\tmp\\dir", "tar.gz", true, "C:\\Windows") ==
        Extraction{"C:\\Windows\\System32\\tar.exe", {"-xf", "..\\ripgrep.tar.gz"}});
  // Windows joins without a trailing separator in root.
  CHECK(extraction("C:\\a\\b.zip", "C:\\a\\sub", "zip", true, "C:\\") ==
        Extraction{"C:\\System32\\tar.exe", {"-xf", "..\\b.zip"}});
  // Different drives return the resolved archive path.
  CHECK(extraction("D:\\x\\ripgrep.zip", "C:\\tmp\\dir", "zip", true, "C:\\Windows") ==
        Extraction{"C:\\Windows\\System32\\tar.exe", {"-xf", "D:\\x\\ripgrep.zip"}});
  // Relative archive and dir resolve against the same drive.
  CHECK(extraction("downloads\\rg.zip", "work\\dir", "zip", true, "C:\\Windows") ==
        Extraction{"C:\\Windows\\System32\\tar.exe", {"-xf", "..\\..\\downloads\\rg.zip"}});
  // Empty SystemRoot stays empty instead of falling back.
  CHECK(extraction("C:\\rg.zip", "C:\\tmp", "zip", true, "") ==
        Extraction{"System32\\tar.exe", {"-xf", "..\\rg.zip"}});
  // A UNC extraction root keeps its server/share.
  CHECK(extraction("\\\\server\\share\\rg.zip", "\\\\server\\share\\dir", "zip", true,
                   "\\\\server\\share\\Windows") ==
        Extraction{"\\\\server\\share\\Windows\\System32\\tar.exe", {"-xf", "..\\rg.zip"}});
}
