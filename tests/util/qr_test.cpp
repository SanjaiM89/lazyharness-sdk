#include <catch2/catch_test_macros.hpp>

#include <fstream>
#include <random>
#include <regex>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "util/base64.hpp"
#include "util/js_text.hpp"
#include "util/qr.hpp"

using namespace lazycode::util::qr;

namespace {

using Grid = std::vector<std::vector<bool>>;

struct Fixture {
  int version;
  std::string text;
  Grid modules;
};

const std::vector<Fixture> &golden() {
  static const std::vector<Fixture> fixtures = [] {
    std::ifstream input(std::string(TEST_DATA_DIR) + "/qr.json");
    REQUIRE(input.good());
    const nlohmann::json data = nlohmann::json::parse(input);
    std::vector<Fixture> result;
    for (const auto &item : data) {
      Fixture fixture{item["version"].get<int>(), item["text"].get<std::string>(), {}};
      for (const auto &row : item["rows"]) {
        std::string bits;
        for (const char digit : row.get<std::string>()) {
          int value = digit <= '9' ? digit - '0' : (digit | 0x20) - 'a' + 10;
          for (int shift = 3; shift >= 0; shift--) bits.push_back(((value >> shift) & 1) ? '1' : '0');
        }
        const size_t first = bits.find('1');
        bits = first == std::string::npos ? "0" : bits.substr(first);
        bits = bits.substr(1);
        std::vector<bool> modules;
        for (const char bit : bits) modules.push_back(bit == '1');
        fixture.modules.push_back(std::move(modules));
      }
      result.push_back(std::move(fixture));
    }
    return result;
  }();
  return fixtures;
}

Grid withBorder(const Grid &modules, int border) {
  const size_t width = modules.size() + static_cast<size_t>(border) * 2;
  Grid result;
  for (int row = 0; row < border; row++) result.emplace_back(width, false);
  for (const auto &source : modules) {
    std::vector<bool> row(static_cast<size_t>(border), false);
    row.insert(row.end(), source.begin(), source.end());
    row.insert(row.end(), static_cast<size_t>(border), false);
    result.push_back(std::move(row));
  }
  for (int row = 0; row < border; row++) result.emplace_back(width, false);
  return result;
}

Grid fromSVG(const std::string &svg) {
  static const std::regex viewBox(R"(viewBox="0 0 (\d+))");
  static const std::regex module(R"(M(\d+),(\d+)h10v10h-10z)");
  std::smatch match;
  REQUIRE(std::regex_search(svg, match, viewBox));
  const size_t width = static_cast<size_t>(std::stoul(match[1].str())) / 10;
  Grid modules(width, std::vector<bool>(width, false));
  for (auto it = std::sregex_iterator(svg.begin(), svg.end(), module); it != std::sregex_iterator(); ++it) {
    const size_t x = static_cast<size_t>(std::stoul((*it)[1].str()));
    const size_t y = static_cast<size_t>(std::stoul((*it)[2].str()));
    modules[y / 10][x / 10] = true;
  }
  return modules;
}

// Reverses the half-block encoding and drops the padding row under the last line.
Grid fromUnicode(const std::string &text) {
  std::vector<std::string> lines;
  size_t start = 0;
  for (size_t index = 0; index <= text.size(); index++) {
    if (index == text.size() || text[index] == '\n') {
      lines.push_back(text.substr(start, index - start));
      start = index + 1;
    }
  }
  std::vector<std::vector<bool>> rows;
  for (const auto &line : lines) {
    std::vector<bool> tops;
    std::vector<bool> bottoms;
    for (const char32_t character : [&line] {
           std::vector<char32_t> codePoints;
           for (size_t index = 0; index < line.size();) {
             const auto lead = static_cast<unsigned char>(line[index]);
             size_t length = 1;
             if ((lead & 0xe0) == 0xc0) length = 2;
             else if ((lead & 0xf0) == 0xe0) length = 3;
             else if ((lead & 0xf8) == 0xf0) length = 4;
             char32_t code = lead & ((1 << (7 - length)) - 1);
             for (size_t offset = 1; offset < length; offset++) code = (code << 6) | (line[index + offset] & 0x3f);
             codePoints.push_back(code);
             index += length;
           }
           return codePoints;
         }()) {
      if (character == 0x2588) {  // full block
        tops.push_back(false);
        bottoms.push_back(false);
      } else if (character == 0x2580) {  // upper half
        tops.push_back(false);
        bottoms.push_back(true);
      } else if (character == 0x2584) {  // lower half
        tops.push_back(true);
        bottoms.push_back(false);
      } else {  // space
        tops.push_back(true);
        bottoms.push_back(true);
      }
    }
    rows.push_back(tops);
    rows.push_back(bottoms);
  }
  const size_t width = lines.empty() ? 0 : [&lines] {
    size_t count = 0;
    for (size_t index = 0; index < lines[0].size();) {
      const auto lead = static_cast<unsigned char>(lines[0][index]);
      index += (lead & 0x80) == 0 ? 1 : (lead & 0xe0) == 0xc0 ? 2 : (lead & 0xf0) == 0xe0 ? 3 : 4;
      count++;
    }
    return count;
  }();
  Grid result;
  for (size_t row = 0; row < width && row < rows.size(); row++) result.push_back(rows[row]);
  return result;
}

std::string randomBase64Url() {
  static std::mt19937 engine(std::random_device{}());
  std::uniform_int_distribution<int> byte(0, 255);
  std::vector<unsigned char> bytes(16);
  for (auto &value : bytes) value = static_cast<unsigned char>(byte(engine));
  std::string encoded = lazycode::util::bytesToBase64(bytes);
  for (char &c : encoded) {
    if (c == '+') c = '-';
    if (c == '/') c = '_';
  }
  while (!encoded.empty() && encoded.back() == '=') encoded.pop_back();
  return encoded;
}

}  // namespace

TEST_CASE("matches the reference encoder at every golden version", "[qr]") {
  for (const auto &fixture : golden()) {
    const Modules modules = encode(fixture.text);
    REQUIRE(static_cast<int>(modules.size()) == fixture.version * 4 + 17);
    REQUIRE(modules == fixture.modules);
  }
}

TEST_CASE("SVG and terminal output reproduce the reference modules", "[qr]") {
  for (const auto &fixture : golden()) {
    if (fixture.version == 23) continue;  // jsQR 1.4.0 cannot read version 23; kept for parity with upstream rows.
    REQUIRE(fromSVG(renderSVG(fixture.text, SvgOptions{.border = 4})) == withBorder(fixture.modules, 4));
    REQUIRE(fromUnicode(renderUnicodeCompact(fixture.text, UnicodeOptions{.border = 1})) ==
            withBorder(fixture.modules, 1));
  }
}

TEST_CASE("random pairing payloads round-trip through the terminal renderer", "[qr]") {
  for (int index = 0; index < 30; index++) {
    nlohmann::json payload;
    payload["code"] = randomBase64Url();
    payload["urls"] = nlohmann::json::array();
    for (int url = 0; url < 1 + (index % 5); url++) {
      payload["urls"].push_back("http://192.168." + std::to_string(index) + "." + std::to_string(url + 1) + ":4096");
    }
    const std::string text = payload.dump();
    const int border = (index % 3) + 1;
    REQUIRE(fromUnicode(renderUnicodeCompact(text, UnicodeOptions{.border = border})) ==
            withBorder(encode(text), border));
  }
}

TEST_CASE("renders the SVG as uqr did", "[qr]") {
  const std::string svg =
      renderSVG("hello", SvgOptions{.border = 4, .blackColor = "currentColor", .whiteColor = "transparent"});
  const std::string prefix =
      "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 290 290\"><rect fill=\"transparent\" width=\"290\" "
      "height=\"290\"/><path fill=\"currentColor\" d=\"M40,40h10v10h-10zM50,40h10v10h-10z";
  REQUIRE(svg.starts_with(prefix));
  REQUIRE(fromSVG(svg) == withBorder(golden()[0].modules, 4));
}

TEST_CASE("renders terminal rows in pairs and shows the background below the last odd row", "[qr]") {
  const std::string rendered = renderUnicodeCompact("hello", UnicodeOptions{.border = 2});
  std::vector<std::string> lines;
  size_t start = 0;
  for (size_t index = 0; index <= rendered.size(); index++) {
    if (index == rendered.size() || rendered[index] == '\n') {
      lines.push_back(rendered.substr(start, index - start));
      start = index + 1;
    }
  }
  REQUIRE(lines.size() == 13);
  for (const auto &line : lines) REQUIRE(lazycode::util::utf8ToUtf16(line).size() == 25);
  std::string firstLine;
  for (int index = 0; index < 25; index++) firstLine += "\u2588";
  REQUIRE(lines[0] == firstLine);
  std::string lastLine;
  for (int index = 0; index < 25; index++) lastLine += "\u2580";
  REQUIRE(lines.back() == lastLine);
  REQUIRE(fromUnicode(rendered) == withBorder(golden()[0].modules, 2));
}

TEST_CASE("rejects text longer than version 40 holds", "[qr]") {
  REQUIRE(encode(std::string(2953, 'a')).size() == 177);
  REQUIRE_THROWS_AS(encode(std::string(2954, 'a')), std::range_error);
}
