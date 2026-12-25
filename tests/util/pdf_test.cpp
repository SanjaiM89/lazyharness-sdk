#include <catch2/catch_test_macros.hpp>

#include <fstream>
#include <iomanip>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include "util/pdf.hpp"

using lazycode::util::pdf::needsPassword;

namespace {

std::string fixture(const std::string &name) {
  std::ifstream input(std::string(TEST_DATA_DIR) + "/pdf/" + name + ".pdf", std::ios::binary);
  REQUIRE(input.good());
  std::ostringstream out;
  out << input.rdbuf();
  return out.str();
}

std::string hexToBytes(const std::string &hex) {
  std::string out;
  for (size_t i = 0; i + 1 < hex.size(); i += 2) {
    out.push_back(static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16)));
  }
  return out;
}

std::string literalString(const std::string &bytes) {
  std::string out = "(";
  for (unsigned char byte : bytes) {
    if (byte == 0x28 || byte == 0x29 || byte == 0x5c) {
      out.push_back('\\');
      out.push_back(static_cast<char>(byte));
    } else if (byte >= 0x20 && byte < 0x7f) {
      out.push_back(static_cast<char>(byte));
    } else {
      std::ostringstream octal;
      octal << '\\' << std::oct << std::setw(3) << std::setfill('0') << static_cast<int>(byte);
      out += octal.str();
    }
  }
  out.push_back(')');
  return out;
}

std::string rewrite(const std::string &name) {
  const std::string text = fixture(name);
  const std::regex pattern(R"(/([OU]) <([0-9a-f]+)>)");
  std::string out;
  auto begin = std::sregex_iterator(text.begin(), text.end(), pattern);
  auto end = std::sregex_iterator();
  size_t last = 0;
  for (auto it = begin; it != end; ++it) {
    out += text.substr(last, static_cast<size_t>(it->position()) - last);
    const std::string key = (*it)[1].str();
    const std::string hex = (*it)[2].str();
    out += "/" + key + " " + literalString(hexToBytes(hex));
    last = static_cast<size_t>(it->position() + it->length());
  }
  out += text.substr(last);
  return out;
}

}  // namespace

TEST_CASE("opens permission-only PDFs without a password", "[pdf]") {
  for (const std::string name : {"plain", "owner-rc40", "owner-rc4", "owner-aes128", "owner-aes256-r5", "owner-aes256"}) {
    REQUIRE_FALSE(needsPassword(fixture(name)));
  }
}

TEST_CASE("needs a password for user-encrypted PDFs", "[pdf]") {
  for (const std::string name : {"user-rc40", "user-rc4", "user-aes128", "user-aes256-r5", "user-aes256"}) {
    REQUIRE(needsPassword(fixture(name)));
  }
}

TEST_CASE("reads the password hashes from literal strings", "[pdf]") {
  REQUIRE_FALSE(needsPassword(rewrite("owner-rc4")));
  REQUIRE(needsPassword(rewrite("user-rc4")));
}

TEST_CASE("needs a password for public-key encryption", "[pdf]") {
  std::string pdf = fixture("owner-rc4");
  const auto at = pdf.find("/Standard");
  REQUIRE(at != std::string::npos);
  pdf.replace(at, std::string("/Standard").size(), "/Adobe.PubSec");
  REQUIRE(needsPassword(pdf));
}

TEST_CASE("leaves a PDF whose encryption dictionary it cannot find to the provider", "[pdf]") {
  const std::string pdf = "%PDF-1.4\n1 0 obj<</Type/Catalog>>endobj\ntrailer<</Root 1 0 R/Encrypt 3 0 R>>\n%%EOF\n";
  REQUIRE_FALSE(needsPassword(pdf));
}

TEST_CASE("ignores non-array /ID entries after the trailer", "[pdf]") {
  const std::string pdf =
      fixture("owner-aes128") + "\n99 0 obj\n<< /Type /StructElem /S /P /ID (elem-1) >>\nendobj\n";
  REQUIRE_FALSE(needsPassword(pdf));
}
