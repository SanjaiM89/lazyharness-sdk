#include <catch2/catch_test_macros.hpp>

#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "util/path.hpp"

using namespace lazycode::util;

namespace {

std::string formDecode(std::string_view value) {
  std::string out;
  for (size_t index = 0; index < value.size(); index++) {
    if (value[index] == '+') {
      out.push_back(' ');
    } else if (value[index] == '%' && index + 2 < value.size()) {
      const auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
      };
      const int high = hex(value[index + 1]);
      const int low = hex(value[index + 2]);
      if (high >= 0 && low >= 0) {
        out.push_back(static_cast<char>(high * 16 + low));
        index += 2;
      } else {
        out.push_back(value[index]);
      }
    } else {
      out.push_back(value[index]);
    }
  }
  return out;
}

nlohmann::json machinePathCases() {
  std::ifstream input(std::string(TEST_DATA_DIR) + "/machine-paths.json");
  REQUIRE(input.good());
  return nlohmann::json::parse(input)["cases"];
}

bool isHex(char value) {
  return (value >= '0' && value <= '9') || (value >= 'a' && value <= 'f') || (value >= 'A' && value <= 'F');
}

}  // namespace

TEST_CASE("reads POSIX and Windows paths with the same rules", "[path]") {
  REQUIRE(getFilename("/repo/src/index.ts") == "index.ts");
  REQUIRE(getFilename("C:\\repo\\src\\index.ts\\") == "index.ts");
  REQUIRE(getDirectory("/repo/src/index.ts") == "/repo/src/");
  REQUIRE(getDirectory("C:\\repo\\src\\index.ts") == "C:/repo/src/");
}

TEST_CASE("preserves root, UNC, mixed, and single-segment behavior", "[path]") {
  REQUIRE(getFilename("\\\\server\\share\\file") == "file");
  REQUIRE(getDirectory("\\\\server\\share\\file") == "//server/share/");
  REQUIRE(getDirectory("C:\\repo/src\\file") == "C:/repo/src/");
  REQUIRE(getDirectory("file") == "/");
  REQUIRE(getFilename("") == "");
  REQUIRE(getDirectory("") == "");
}

TEST_CASE("reads the filename from each path", "[path]") {
  const std::vector<std::pair<std::string, std::string>> rows = {
      {"/repo/src/index.ts///", "index.ts"}, {"C:\\repo\\src\\index.ts", "index.ts"},
      {"C:\\repo/src\\file", "file"},         {"C:/repo\\src/file/\\", "file"},
      {"/", ""},                             {"\\", ""},
      {"/\\/\\", ""},                         {"C:\\", "C:"},
      {"file", "file"},                      {"", ""},
  };
  for (const auto &[path, filename] : rows) REQUIRE(getFilename(path) == filename);
}

TEST_CASE("keeps filename truncation stable", "[path]") {
  REQUIRE(getFilenameTruncated("/repo/long-component-name.tsx", 16) == "long-compon\xE2\x80\xA6.tsx");
  REQUIRE(truncateMiddle("abcdefghijklmnop", 9) == "abcd\xE2\x80\xA6mnop");
}

TEST_CASE("truncates in the middle without overflowing small widths", "[path]") {
  REQUIRE(truncateMiddle("abcdefghij", 0) == "");
  REQUIRE(truncateMiddle("abcdefghij", 1) == "\xE2\x80\xA6");
  REQUIRE(truncateMiddle("abcdefghij", 2) == "a\xE2\x80\xA6");
  REQUIRE(truncateMiddle("abcdefghij", 3) == "a\xE2\x80\xA6j");
  REQUIRE(truncateMiddle("abcdefghij", 4) == "ab\xE2\x80\xA6j");
  REQUIRE(truncateMiddle("abcd", 4) == "abcd");
  REQUIRE(truncateMiddle("abcd", 10) == "abcd");
  REQUIRE(truncateMiddle("a", 1) == "a");
}

TEST_CASE("encodes file paths", "[path]") {
  const std::vector<std::pair<std::string, std::string>> rows = {
      {"/home/user/project/README.md", "/home/user/project/README.md"},
      {"/home/user/file#name with spaces.txt", "/home/user/file%23name%20with%20spaces.txt"},
      {"/path/to/file#with?special%chars&more.txt", "/path/to/file%23with%3Fspecial%25chars%26more.txt"},
      {"/path/to/file?name.txt", "/path/to/file%3Fname.txt"},
      {"/path/to/file%name.txt", "/path/to/file%25name.txt"},
      {"/home/user/\xE6\x96\x87\xE6\xA1\xA3/README.md", "/home/user/%E6%96%87%E6%A1%A3/README.md"},
      {"/", "/"},
      {"", ""},
      {"//path//to///file.txt", "//path//to///file.txt"},
      {"src/components/App.tsx", "src/components/App.tsx"},
      {"src\\components\\App.tsx", "src/components/App.tsx"},
      {"D:\\dev\\projects\\opencode\\README.bs.md", "/D:/dev/projects/opencode/README.bs.md"},
      {"D:\\dev\\projects\\opencode/README.bs.md", "/D:/dev/projects/opencode/README.bs.md"},
      {"C:\\Program Files\\MyApp\\file with spaces.txt", "/C:/Program%20Files/MyApp/file%20with%20spaces.txt"},
      {"D:\\projects\\file#name with ?marks.txt", "/D:/projects/file%23name%20with%20%3Fmarks.txt"},
      {"C:\\", "/C:/"},
      {"c:\\users\\test\\file.txt", "/c:/users/test/file.txt"},
      {"D:", "/D:"},
      {"C:\\Users\\test\\", "/C:/Users/test/"},
      {"C:\\Users\\..\\test\\.\\file.txt", "/C:/Users/../test/./file.txt"},
      {"/D:/path/file.txt", "/D:/path/file.txt"},
  };
  for (const auto &[input, expected] : rows) REQUIRE(encodeFilePath(input) == expected);
}

TEST_CASE("every encoded path forms a file URL that keeps its query", "[path]") {
  const std::vector<std::string> inputs = {
      "/home/user/project/README.md",
      "/home/user/file#name with spaces.txt",
      "/path/to/file#with?special%chars&more.txt",
      "/home/user/\xE6\x96\x87\xE6\xA1\xA3/README.md",
      "/",
      "",
      "D:\\dev\\projects\\opencode\\README.bs.md",
      "C:\\Program Files\\MyApp\\file with spaces.txt",
  };
  for (const auto &input : inputs) {
    const std::string encoded = encodeFilePath(input);
    REQUIRE(encoded.find(' ') == std::string::npos);
    REQUIRE(encoded.find('?') == std::string::npos);
    REQUIRE(encoded.find('#') == std::string::npos);
    for (size_t index = 0; index < encoded.size(); index++) {
      if (encoded[index] != '%') continue;
      REQUIRE(index + 2 < encoded.size());
      REQUIRE(isHex(encoded[index + 1]));
      REQUIRE(isHex(encoded[index + 2]));
    }
  }
}

TEST_CASE("lowercases Windows drive and UNC paths while preserving POSIX case", "[path]") {
  REQUIRE(comparablePathKey("C:\\Repo\\Sub\\") == "c:/repo/sub");
  REQUIRE(comparablePathKey("c:/REPO/sub") == "c:/repo/sub");
  REQUIRE(comparablePathKey("\\\\Server\\Share\\Repo\\") == "//server/share/repo");
  REQUIRE(comparablePathKey("/Users/Example/Repo/") == "/Users/Example/Repo");
  REQUIRE(comparablePathKey("/") == "/");
}

TEST_CASE("parses accepted machine paths", "[path]") {
  for (const auto &item : machinePathCases()) {
    if (item.contains("valid")) continue;
    const std::string text = item["text"];
    const auto parsed = parseMachinePath(text);
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->machine == item["machine"].get<std::string>());
    REQUIRE(parsed->path == item["path"].get<std::string>());
    REQUIRE(isMachinePath(text));
    const auto url = machineFileURL("http://h", text);
    REQUIRE(url.has_value());
    const std::string expected = "http://h/api/experimental/machine/file/read?path=";
    REQUIRE(url->starts_with(expected));
    REQUIRE(formDecode(url->substr(expected.size())) == item["url"].get<std::string>());
  }
}

TEST_CASE("rejects refused machine paths", "[path]") {
  for (const auto &item : machinePathCases()) {
    if (!item.contains("valid")) continue;
    const std::string text = item["text"];
    REQUIRE_FALSE(parseMachinePath(text).has_value());
    REQUIRE_FALSE(isMachinePath(text));
    REQUIRE_FALSE(machineFileURL("http://h", text).has_value());
  }
}

TEST_CASE("builds read and list URLs with forward slashes for Windows paths", "[path]") {
  REQUIRE(machineFileURL("http://127.0.0.1:4096/", "win:C:\\Users\\rootk\\with space\\a.txt") ==
          "http://127.0.0.1:4096/api/experimental/machine/file/read?path=win%3AC%3A%2FUsers%2Frootk%2Fwith+space%2Fa.txt");
  REQUIRE(machineFileURL("http://h/base", "win:~\\files", "list") ==
          "http://h/base/api/experimental/machine/file/list?path=win%3A%7E%2Ffiles");
  REQUIRE(machineFileURL("http://h", "lnx:/tmp/a\\b#c.txt") ==
          "http://h/api/experimental/machine/file/read?path=lnx%3A%2Ftmp%2Fa%5Cb%23c.txt");
  REQUIRE_FALSE(machineFileURL("http://h", "/tmp/a.txt").has_value());
}
