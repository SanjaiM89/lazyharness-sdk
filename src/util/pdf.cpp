#include "util/pdf.hpp"

#include <openssl/evp.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lazycode::util::pdf {
namespace {

const std::string PADDING = [] {
  const std::string hex = "28bf4e5e4e758a4164004e56fffa01082e2e00b6d0683e802f0ca9fe6453697a";
  std::string out;
  out.reserve(32);
  for (size_t i = 0; i + 1 < hex.size(); i += 2) {
    out.push_back(static_cast<char>((std::stoi(hex.substr(i, 2), nullptr, 16))));
  }
  return out;
}();

bool isWhite(unsigned char ch) {
  return ch == 0 || ch == '\t' || ch == '\n' || ch == '\f' || ch == '\r' || ch == ' ';
}

bool isHexDigit(unsigned char ch) {
  return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
}

int hexValue(unsigned char ch) {
  if (ch >= '0' && ch <= '9') return ch - '0';
  if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
  return ch - 'A' + 10;
}

std::string hexToBytes(const std::string &hex) {
  std::string out;
  int high = -1;
  for (unsigned char ch : hex) {
    if (!isHexDigit(ch)) continue;
    if (high < 0) {
      high = hexValue(ch);
    } else {
      out.push_back(static_cast<char>((high << 4) | hexValue(ch)));
      high = -1;
    }
  }
  if (high >= 0) out.push_back(static_cast<char>(high << 4));
  return out;
}

std::string sliceBytes(const std::string &data, size_t start, size_t end) {
  start = std::min(start, data.size());
  end = std::min(end, data.size());
  if (end <= start) return {};
  return data.substr(start, end - start);
}

// --- PDF object parser ------------------------------------------------------

struct Value;
using Map = std::map<std::string, Value>;
using Array = std::vector<Value>;

struct Value {
  enum class Kind { Undefined, String, Number, Bool, Bytes, MapValue, ArrayValue, Ref };

  Kind kind = Kind::Undefined;
  std::string text;  // String or Bytes
  double number = 0;
  bool boolean = false;
  std::shared_ptr<Map> map;
  std::shared_ptr<Array> array;
  int refObject = 0;
  int refGeneration = 0;

  static Value undefined() { return Value{}; }
  static Value string(std::string value) {
    Value out;
    out.kind = Kind::String;
    out.text = std::move(value);
    return out;
  }
  static Value numberValue(double value) {
    Value out;
    out.kind = Kind::Number;
    out.number = value;
    return out;
  }
  static Value boolValue(bool value) {
    Value out;
    out.kind = Kind::Bool;
    out.boolean = value;
    return out;
  }
  static Value bytes(std::string value) {
    Value out;
    out.kind = Kind::Bytes;
    out.text = std::move(value);
    return out;
  }
  static Value mapValue(std::shared_ptr<Map> value) {
    Value out;
    out.kind = Kind::MapValue;
    out.map = std::move(value);
    return out;
  }
  static Value arrayValue(std::shared_ptr<Array> value) {
    Value out;
    out.kind = Kind::ArrayValue;
    out.array = std::move(value);
    return out;
  }
  static Value reference(int object, int generation) {
    Value out;
    out.kind = Kind::Ref;
    out.refObject = object;
    out.refGeneration = generation;
    return out;
  }
};

const Value &undefinedValue() {
  static const Value value;
  return value;
}

bool startsWith(const std::string &text, size_t index, std::string_view needle) {
  if (index > text.size() || text.size() - index < needle.size()) return false;
  return std::memcmp(text.data() + index, needle.data(), needle.size()) == 0;
}

size_t skipSpace(const std::string &text, size_t start) {
  size_t at = start;
  while (at < text.size()) {
    const unsigned char ch = static_cast<unsigned char>(text[at]);
    if (isWhite(ch)) {
      ++at;
      continue;
    }
    if (ch != '%') return at;
    while (at < text.size() && text[at] != '\n' && text[at] != '\r') ++at;
  }
  return at;
}

bool isNumberToken(const std::string &token) {
  size_t i = 0;
  const size_t size = token.size();
  if (i < size && (token[i] == '+' || token[i] == '-')) ++i;
  if (i < size && token[i] == '.') {
    ++i;
    const size_t digitsStart = i;
    while (i < size && token[i] >= '0' && token[i] <= '9') ++i;
    return i == size && i > digitsStart;
  }
  const size_t digitsStart = i;
  while (i < size && token[i] >= '0' && token[i] <= '9') ++i;
  if (i == digitsStart) return false;
  if (i < size && token[i] == '.') {
    ++i;
    while (i < size && token[i] >= '0' && token[i] <= '9') ++i;
  }
  return i == size;
}

bool forbiddenTokenChar(unsigned char ch) {
  return isWhite(ch) || ch == '(' || ch == ')' || ch == '<' || ch == '>' || ch == '[' || ch == ']' || ch == '{' ||
         ch == '}' || ch == '/' || ch == '%';
}

struct ParsedValue {
  Value value;
  size_t end = 0;
};

std::optional<ParsedValue> parseValue(const std::string &text, size_t start);

std::optional<ParsedValue> parseLiteral(const std::string &text, size_t start) {
  std::string bytes;
  int depth = 1;
  for (size_t at = start + 1; at < text.size(); ++at) {
    const unsigned char ch = static_cast<unsigned char>(text[at]);
    if (ch == ')' && --depth == 0) return ParsedValue{Value::bytes(std::move(bytes)), at + 1};
    if (ch == '(') ++depth;
    if (ch != '\\') {
      bytes.push_back(static_cast<char>(ch));
      continue;
    }
    ++at;
    if (at >= text.size()) return std::nullopt;
    const unsigned char next = static_cast<unsigned char>(text[at]);
    if (next >= '0' && next <= '7') {
      int value = 0;
      int digits = 0;
      size_t cursor = at;
      while (cursor < text.size() && digits < 3 && text[cursor] >= '0' && text[cursor] <= '7') {
        value = value * 8 + (text[cursor] - '0');
        ++cursor;
        ++digits;
      }
      bytes.push_back(static_cast<char>(value & 255));
      at = cursor - 1;
      continue;
    }
    if (next == '\r' && at + 1 < text.size() && text[at + 1] == '\n') ++at;
    if (next == '\r' || next == '\n') continue;
    int escaped = -1;
    switch (next) {
      case 'n': escaped = 10; break;
      case 'r': escaped = 13; break;
      case 't': escaped = 9; break;
      case 'b': escaped = 8; break;
      case 'f': escaped = 12; break;
      default: break;
    }
    bytes.push_back(static_cast<char>(escaped >= 0 ? escaped : next));
  }
  return std::nullopt;
}

std::optional<ParsedValue> parseValue(const std::string &text, size_t start) {
  const size_t index = skipSpace(text, start);
  if (index >= text.size()) return std::nullopt;
  const unsigned char ch = static_cast<unsigned char>(text[index]);

  if (startsWith(text, index, "<<")) {
    auto map = std::make_shared<Map>();
    size_t at = skipSpace(text, index + 2);
    while (at < text.size() && !startsWith(text, at, ">>")) {
      const auto key = parseValue(text, at);
      if (!key || key->value.kind != Value::Kind::String || key->value.text.empty() || key->value.text[0] != '/') {
        return std::nullopt;
      }
      const auto value = parseValue(text, key->end);
      if (!value) return std::nullopt;
      (*map)[key->value.text.substr(1)] = value->value;
      at = skipSpace(text, value->end);
    }
    return ParsedValue{Value::mapValue(std::move(map)), at + 2};
  }
  if (ch == '<') {
    const size_t end = text.find('>', index);
    if (end == std::string::npos) return std::nullopt;
    std::string hex = text.substr(index + 1, end - index - 1);
    hex.erase(std::remove_if(hex.begin(), hex.end(), [](unsigned char c) { return !isHexDigit(c); }), hex.end());
    if (hex.size() % 2 == 1) hex.push_back('0');
    return ParsedValue{Value::bytes(hexToBytes(hex)), end + 1};
  }
  if (ch == '(') return parseLiteral(text, index);
  if (ch == '[') {
    auto items = std::make_shared<Array>();
    size_t at = skipSpace(text, index + 1);
    while (at < text.size() && text[at] != ']') {
      const auto item = parseValue(text, at);
      if (!item) return std::nullopt;
      items->push_back(item->value);
      at = skipSpace(text, item->end);
    }
    return ParsedValue{Value::arrayValue(std::move(items)), at + 1};
  }

  const size_t limit = std::min(text.size(), index + 256);
  size_t cursor = index;
  if (cursor < limit && text[cursor] == '/') ++cursor;
  while (cursor < limit && !forbiddenTokenChar(static_cast<unsigned char>(text[cursor]))) ++cursor;
  const std::string token = text.substr(index, cursor - index);
  const size_t end = index + token.size();
  if (!token.empty() && token[0] == '/') return ParsedValue{Value::string(token), end};
  if (token == "true" || token == "false") return ParsedValue{Value::boolValue(token == "true"), end};
  if (!isNumberToken(token)) {
    if (token.empty()) return std::nullopt;
    return ParsedValue{Value::undefined(), end};
  }

  // A reference: `obj gen R`, but only after a plain digit token.
  const std::string tail = text.substr(end, 32);
  size_t pos = 0;
  auto isSpace = [](unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\f' || c == '\r' || c == '\v';
  };
  auto takeSpaces = [&]() {
    const size_t before = pos;
    while (pos < tail.size() && isSpace(static_cast<unsigned char>(tail[pos]))) ++pos;
    return pos > before;
  };
  if (takeSpaces()) {
    const size_t digitsStart = pos;
    while (pos < tail.size() && tail[pos] >= '0' && tail[pos] <= '9') ++pos;
    if (pos > digitsStart && takeSpaces() && pos < tail.size() && tail[pos] == 'R') {
      const std::string generation = tail.substr(digitsStart, pos - digitsStart);
      ++pos;
      const bool lookahead = pos >= tail.size() || forbiddenTokenChar(static_cast<unsigned char>(tail[pos]));
      const bool allDigits = !token.empty() &&
                             std::all_of(token.begin(), token.end(), [](unsigned char c) { return c >= '0' && c <= '9'; });
      if (lookahead && allDigits) {
        try {
          return ParsedValue{Value::reference(std::stoi(token), std::stoi(generation)), end + pos};
        } catch (...) {
        }
      }
    }
  }
  return ParsedValue{Value::numberValue(std::stod(token)), end};
}

// The newest `/key ...` value, optionally accepting only values matching `accept`.
template <class Accept>
Value lastValue(const std::string &text, const std::string &key, Accept accept) {
  const std::string needle = "/" + key;
  std::vector<size_t> matches;
  size_t pos = 0;
  while (true) {
    const size_t found = text.find(needle, pos);
    if (found == std::string::npos) break;
    const size_t after = found + needle.size();
    const bool blocked =
        after < text.size() &&
        ((text[after] >= 'A' && text[after] <= 'Z') || (text[after] >= 'a' && text[after] <= 'z') ||
         (text[after] >= '0' && text[after] <= '9') || text[after] == '#');
    if (!blocked) {
      matches.push_back(found);
      pos = after;
    } else {
      pos = found + 1;
    }
  }
  for (auto it = matches.rbegin(); it != matches.rend(); ++it) {
    const auto parsed = parseValue(text, *it + needle.size());
    if (!parsed) continue;
    if (!accept(parsed->value)) continue;
    return parsed->value;
  }
  return Value::undefined();
}

std::optional<std::shared_ptr<Map>> encryptDictionary(const std::string &text) {
  const Value value = lastValue(text, "Encrypt", [](const Value &) { return true; });
  if (value.kind == Value::Kind::MapValue) return value.map;
  if (value.kind != Value::Kind::Ref) return std::nullopt;

  const std::string ref = std::to_string(value.refObject);
  const std::string generation = std::to_string(value.refGeneration);
  size_t matchEnd = std::string::npos;
  size_t pos = 0;
  while (pos < text.size()) {
    bool matched = false;
    if (text.compare(pos, ref.size(), ref) == 0) {
      const bool precededDigit = pos > 0 && text[pos - 1] >= '0' && text[pos - 1] <= '9';
      if (!precededDigit) {
        size_t cursor = pos + ref.size();
        const size_t spaceStart = cursor;
        while (cursor < text.size() && isWhite(static_cast<unsigned char>(text[cursor]))) ++cursor;
        if (cursor > spaceStart && text.compare(cursor, generation.size(), generation) == 0) {
          cursor += generation.size();
          const size_t spaceStart2 = cursor;
          while (cursor < text.size() && isWhite(static_cast<unsigned char>(text[cursor]))) ++cursor;
          if (cursor > spaceStart2 && text.compare(cursor, 3, "obj") == 0) {
            cursor += 3;
            const bool followedAlnum =
                cursor < text.size() &&
                ((text[cursor] >= 'A' && text[cursor] <= 'Z') || (text[cursor] >= 'a' && text[cursor] <= 'z') ||
                 (text[cursor] >= '0' && text[cursor] <= '9'));
            if (!followedAlnum) {
              matchEnd = cursor;
              matched = true;
            }
          }
        }
      }
    }
    pos = matched ? matchEnd : pos + 1;
  }
  if (matchEnd == std::string::npos) return std::nullopt;
  const auto dictionary = parseValue(text, matchEnd);
  if (!dictionary || dictionary->value.kind != Value::Kind::MapValue) return std::nullopt;
  return dictionary->value.map;
}

// --- Crypto -----------------------------------------------------------------

std::string digest(const EVP_MD *md, const std::string &data) {
  unsigned char out[EVP_MAX_MD_SIZE];
  unsigned int size = 0;
  EVP_Digest(data.data(), data.size(), out, &size, md, nullptr);
  return std::string(reinterpret_cast<char *>(out), size);
}

std::string digestParts(const EVP_MD *md, const std::vector<std::string> &parts) {
  EVP_MD_CTX *ctx = EVP_MD_CTX_new();
  EVP_DigestInit_ex(ctx, md, nullptr);
  for (const auto &part : parts) EVP_DigestUpdate(ctx, part.data(), part.size());
  unsigned char out[EVP_MAX_MD_SIZE];
  unsigned int size = 0;
  EVP_DigestFinal_ex(ctx, out, &size);
  EVP_MD_CTX_free(ctx);
  return std::string(reinterpret_cast<char *>(out), size);
}

std::string md5Parts(const std::vector<std::string> &parts) { return digestParts(EVP_md5(), parts); }

std::string aes128Cbc(const std::string &key, const std::string &iv, const std::string &data) {
  EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
  EVP_EncryptInit_ex(ctx, EVP_aes_128_cbc(), nullptr, reinterpret_cast<const unsigned char *>(key.data()),
                     reinterpret_cast<const unsigned char *>(iv.data()));
  EVP_CIPHER_CTX_set_padding(ctx, 0);
  std::string out(data.size() + 16, '\0');
  int length1 = 0;
  int length2 = 0;
  EVP_EncryptUpdate(ctx, reinterpret_cast<unsigned char *>(out.data()), &length1,
                    reinterpret_cast<const unsigned char *>(data.data()), static_cast<int>(data.size()));
  EVP_EncryptFinal_ex(ctx, reinterpret_cast<unsigned char *>(out.data()) + length1, &length2);
  EVP_CIPHER_CTX_free(ctx);
  out.resize(static_cast<size_t>(length1 + length2));
  return out;
}

std::string rc4(const std::string &key, const std::string &data) {
  unsigned char state[256];
  for (int i = 0; i < 256; ++i) state[i] = static_cast<unsigned char>(i);
  for (int i = 0, j = 0; i < 256; ++i) {
    j = (j + state[i] + static_cast<unsigned char>(key[static_cast<size_t>(i) % key.size()])) & 255;
    std::swap(state[i], state[j]);
  }
  std::string out(data.size(), '\0');
  for (size_t index = 0, i = 0, j = 0; index < data.size(); ++index) {
    i = (i + 1) & 255;
    j = (j + state[i]) & 255;
    std::swap(state[i], state[j]);
    out[index] = static_cast<char>(static_cast<unsigned char>(data[index]) ^ state[(state[i] + state[j]) & 255]);
  }
  return out;
}

uint32_t jsToInt32(double value) {
  if (!std::isfinite(value)) return 0;
  double t = std::trunc(value);
  t = std::fmod(t, 4294967296.0);
  if (t < 0) t += 4294967296.0;
  return static_cast<uint32_t>(t);
}

std::string fileKey(const std::string &owner, const Value &permissions, const std::string &id, double revision,
                    size_t length, bool metadata) {
  std::string permissionBytes(4, '\0');
  const uint32_t bits = permissions.kind == Value::Kind::Number ? jsToInt32(permissions.number) : 0;
  permissionBytes[0] = static_cast<char>(bits & 0xff);
  permissionBytes[1] = static_cast<char>((bits >> 8) & 0xff);
  permissionBytes[2] = static_cast<char>((bits >> 16) & 0xff);
  permissionBytes[3] = static_cast<char>((bits >> 24) & 0xff);
  std::vector<std::string> parts = {PADDING, sliceBytes(owner, 0, 32), permissionBytes, id};
  if (revision >= 4 && !metadata) parts.push_back(std::string("\xff\xff\xff\xff", 4));
  std::string key = sliceBytes(md5Parts(parts), 0, length);
  if (revision < 3) return key;
  for (int round = 0; round < 50; ++round) key = sliceBytes(md5Parts({key}), 0, length);
  return key;
}

std::string hardened(const std::string &salt, double revision) {
  std::string key = digest(EVP_sha256(), salt);
  if (revision == 5) return key;
  int last = 0;
  for (int64_t round = 0; round < 64 || last > round - 32; ++round) {
    std::string block;
    block.reserve(key.size() * 64);
    for (int i = 0; i < 64; ++i) block += key;
    const std::string encrypted = aes128Cbc(key.substr(0, 16), key.substr(16, 16), block);
    int sum = 0;
    for (int i = 0; i < 16 && i < static_cast<int>(encrypted.size()); ++i) {
      sum += static_cast<unsigned char>(encrypted[static_cast<size_t>(i)]);
    }
    switch (sum % 3) {
      case 0: key = digest(EVP_sha256(), encrypted); break;
      case 1: key = digest(EVP_sha384(), encrypted); break;
      default: key = digest(EVP_sha512(), encrypted); break;
    }
    last = static_cast<unsigned char>(encrypted.back());
  }
  return sliceBytes(key, 0, 32);
}

}  // namespace

bool needsPassword(std::string_view bytes) {
  const std::string text(bytes);
  if (text.find("/Encrypt") == std::string::npos) return false;
  const auto encrypt = encryptDictionary(text);
  if (!encrypt) return false;
  const auto &dict = **encrypt;

  if (const auto filter = dict.find("Filter"); filter != dict.end() && filter->second.kind == Value::Kind::String &&
                                                     filter->second.text != "/Standard") {
    return true;
  }
  const auto revisionIt = dict.find("R");
  const auto ownerIt = dict.find("O");
  const auto userIt = dict.find("U");
  if (revisionIt == dict.end() || revisionIt->second.kind != Value::Kind::Number ||
      ownerIt == dict.end() || ownerIt->second.kind != Value::Kind::Bytes ||
      userIt == dict.end() || userIt->second.kind != Value::Kind::Bytes) {
    return false;
  }
  const double revision = revisionIt->second.number;
  const std::string &owner = ownerIt->second.text;
  const std::string &user = userIt->second.text;

  if (revision >= 5) {
    return hardened(sliceBytes(user, 32, 40), revision) != sliceBytes(user, 0, 32);
  }

  const Value id = lastValue(text, "ID", [](const Value &value) {
    return value.kind == Value::Kind::ArrayValue && value.array && !value.array->empty() &&
           (*value.array)[0].kind == Value::Kind::Bytes;
  });
  std::string first;
  if (id.kind == Value::Kind::ArrayValue && id.array && !id.array->empty() &&
      (*id.array)[0].kind == Value::Kind::Bytes) {
    first = (*id.array)[0].text;
  }

  const Value version = dict.contains("V") ? dict.at("V") : undefinedValue();
  const Value lengthValue = dict.contains("Length") ? dict.at("Length") : undefinedValue();
  const size_t keyLength =
      (version.kind == Value::Kind::Number && version.number == 4)
          ? 16
          : ((revision == 2 || lengthValue.kind != Value::Kind::Number)
                 ? 5
                 : static_cast<size_t>(std::trunc(lengthValue.number / 8)));
  const bool metadata = !(dict.contains("EncryptMetadata") && dict.at("EncryptMetadata").kind == Value::Kind::Bool &&
                          !dict.at("EncryptMetadata").boolean);
  const std::string key = fileKey(
      owner, dict.contains("P") ? dict.at("P") : undefinedValue(), first, revision, keyLength, metadata);

  if (revision == 2) return rc4(key, PADDING) != sliceBytes(user, 0, 32);

  std::string check = md5Parts({PADDING, first});
  for (int round = 0; round < 20; ++round) {
    std::string mapped = key;
    for (char &ch : mapped) ch = static_cast<char>(static_cast<unsigned char>(ch) ^ round);
    check = rc4(mapped, check);
  }
  return check != sliceBytes(user, 0, 16);
}

}  // namespace lazycode::util::pdf
