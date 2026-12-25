#include "schema/identity.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <utility>

#include "schema/go_refusal.hpp"

namespace lazycode::schema::identity {
namespace {

bool isSpace(char value) {
  return value == ' ' || value == '\t' || value == '\n' || value == '\r' || value == '\f' || value == '\v';
}

std::string trim(std::string_view value) {
  size_t begin = 0;
  size_t end = value.size();
  while (begin < end && isSpace(value[begin])) ++begin;
  while (end > begin && isSpace(value[end - 1])) --end;
  return std::string(value.substr(begin, end - begin));
}

std::string asciiLower(std::string_view value) {
  std::string out;
  out.reserve(value.size());
  for (const char character : value) {
    out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
  }
  return out;
}

std::string trimTrailingSlashes(std::string value) {
  while (!value.empty() && value.back() == '/') value.pop_back();
  return value;
}

// Mirrors Buffer.from(value, "base64url"): accepts both base64 and base64url
// alphabets, ignores padding, whitespace and other non-alphabet characters,
// and drops leftover bits.
std::vector<uint8_t> decodeBase64UrlLenient(std::string_view value) {
  std::vector<uint8_t> out;
  out.reserve(value.size() / 4 * 3);
  uint32_t buffer = 0;
  int bits = 0;
  for (const char raw : value) {
    int decoded = -1;
    const unsigned char ch = static_cast<unsigned char>(raw);
    if (ch >= 'A' && ch <= 'Z') {
      decoded = ch - 'A';
    } else if (ch >= 'a' && ch <= 'z') {
      decoded = ch - 'a' + 26;
    } else if (ch >= '0' && ch <= '9') {
      decoded = ch - '0' + 52;
    } else if (ch == '+' || ch == '-') {
      decoded = 62;
    } else if (ch == '/' || ch == '_') {
      decoded = 63;
    }
    if (decoded < 0) continue;
    buffer = (buffer << 6) | static_cast<uint32_t>(decoded);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out.push_back(static_cast<uint8_t>((buffer >> bits) & 0xff));
    }
  }
  return out;
}

void requireTag(ObjectDecoder &fields, std::string_view expected) {
  if (fields.required<std::string>("_tag") != expected) {
    fields.fail("_tag", "expected " + std::string(expected));
  }
}

}  // namespace

std::string integrationID(const std::string &id) { return "identity:" + id; }

std::string NotFoundError::message() const {
  return "Identity \"" + identity + "\" isn't defined. Add it to \"identities\" in your config.";
}

std::string SignInRequiredError::message() const {
  const std::string prefix = reason && !reason->empty() ? *reason + ". " : "";
  return prefix + "Sign in to " + name + " in /connect.";
}

std::string TokenError::message() const {
  return "Could not get a token for " + name + ": " + detail;
}

Identities configured(const std::vector<config::Entry> &entries) {
  Identities out;
  for (const auto &entry : entries) {
    const auto *document = std::get_if<config::Document>(&entry);
    if (!document || !document->info.identities) continue;
    for (const auto &[id, info] : *document->info.identities) out.insert_or_assign(id, info);
  }
  return out;
}

std::set<std::string> referenced(const Headers &headers) {
  std::set<std::string> out;
  static constexpr std::string_view prefix = "{identity:";
  for (const auto &[key, value] : headers) {
    (void)key;
    size_t cursor = 0;
    while (true) {
      const size_t open = value.find(prefix, cursor);
      if (open == std::string::npos) break;
      const size_t content = open + prefix.size();
      const size_t close = value.find('}', content);
      if (close != std::string::npos && close > content) {
        out.insert(value.substr(content, close - content));
        cursor = close + 1;
      } else {
        cursor = open + 1;
      }
    }
  }
  return out;
}

std::set<std::string> referenced(const std::optional<Headers> &headers) {
  if (!headers) return {};
  return referenced(*headers);
}

Headers bearer(const std::optional<Headers> &headers, const std::string &token) {
  Headers out;
  if (headers) {
    for (const auto &[key, value] : *headers) {
      if (asciiLower(key) == "authorization") continue;
      out[key] = value;
    }
  }
  out["Authorization"] = "Bearer " + token;
  return out;
}

Headers bearer(const Headers &headers, const std::string &token) {
  return bearer(std::optional<Headers>{headers}, token);
}

std::optional<Headers> requestHeaders(const RequestHeadersInput &input) {
  if (referenced(input.headers).contains(input.identity)) return input.filled;
  return bearer(input.filled, input.token);
}

bool owns(const config::identity::Oidc &identity, const credential::OAuth &credential) {
  if (credential.methodID != METHOD) return false;
  if (!credential.metadata) return false;
  const auto issuer = credential.metadata->find("issuer");
  if (issuer == credential.metadata->end() || !issuer->second.is_string()) return false;
  if (trimTrailingSlashes(issuer->second.get<std::string>()) != trimTrailingSlashes(identity.issuer)) return false;
  const auto client = credential.metadata->find("client_id");
  if (client == credential.metadata->end() || !client->second.is_string()) return false;
  return client->second.get<std::string>() == identity.client_id;
}

std::optional<Claims> claims(std::string_view jwt) {
  const size_t first = jwt.find('.');
  if (first == std::string_view::npos) return std::nullopt;
  const size_t second = jwt.find('.', first + 1);
  const std::string_view payload =
      second == std::string_view::npos ? jwt.substr(first + 1) : jwt.substr(first + 1, second - first - 1);
  const std::vector<uint8_t> bytes = decodeBase64UrlLenient(payload);
  const std::string text(bytes.begin(), bytes.end());
  Json parsed;
  try {
    parsed = Json::parse(text.begin(), text.end(), nullptr, false);
  } catch (...) {
    return std::nullopt;
  }
  if (parsed.is_discarded() || !parsed.is_object()) return std::nullopt;

  Claims out;
  const auto exp = parsed.find("exp");
  if (exp != parsed.end()) {
    if (!exp->is_number()) return std::nullopt;
    out.exp = exp->get<double>();
  }
  auto readString = [&](const char *key, std::optional<std::string> &target) -> bool {
    const auto found = parsed.find(key);
    if (found == parsed.end()) return true;
    if (!found->is_string()) return false;
    target = found->get<std::string>();
    return true;
  };
  if (!readString("email", out.email)) return std::nullopt;
  if (!readString("preferred_username", out.preferred_username)) return std::nullopt;
  if (!readString("name", out.name)) return std::nullopt;
  return out;
}

std::optional<double> expiry(std::string_view jwt) {
  const auto decoded = claims(jwt);
  if (!decoded || !decoded->exp) return std::nullopt;
  return *decoded->exp * 1000.0;
}

ProviderMap providers(const std::vector<config::Entry> &entries, const DocumentFilter &isIntegrationDocument) {
  ProviderMap out;
  for (const auto &entry : entries) {
    const auto *document = std::get_if<config::Document>(&entry);
    if (!document) continue;
    if (isIntegrationDocument && isIntegrationDocument(*document)) continue;
    if (!document->info.providers) continue;
    for (const auto &[id, provider] : *document->info.providers) {
      if (!provider.identity || provider.identity->empty()) continue;
      out.insert_or_assign(id, ProviderRef{*provider.identity, provider.name});
    }
  }
  return out;
}

std::optional<CommandOutput> parseOutput(std::string_view stdout) {
  const std::string text = trim(stdout);
  if (text.empty() || text.front() != '{') {
    if (text.empty()) return std::nullopt;
    return CommandOutput{text, std::nullopt};
  }

  Json parsed;
  try {
    parsed = Json::parse(text.begin(), text.end(), nullptr, false);
  } catch (...) {
    return std::nullopt;
  }
  if (parsed.is_discarded() || !parsed.is_object()) return std::nullopt;
  const auto token = parsed.find("token");
  if (token == parsed.end() || !token->is_string()) return std::nullopt;
  const std::string value = token->get<std::string>();
  if (value.empty()) return std::nullopt;

  CommandOutput out;
  out.token = value;
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const auto at = parsed.find("expires_at");
  if (at != parsed.end()) {
    if (at->is_number()) {
      const double millis = at->get<double>() * 1000.0;
      out.expires = std::isfinite(millis) ? millis : nan;
    } else if (at->is_string()) {
      const auto date = go_refusal::parseDate(at->get<std::string>());
      out.expires = date ? std::optional<double>{static_cast<double>(*date)} : std::optional<double>{nan};
    } else {
      out.expires = nan;
    }
  }
  return out;
}

}  // namespace lazycode::schema::identity

namespace lazycode::schema {
namespace id = identity;

id::NotFoundError Codec<id::NotFoundError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  identity::requireTag(fields, id::NotFoundError::type);
  id::NotFoundError out;
  out.identity = fields.required<std::string>("identity");
  return out;
}

Json Codec<id::NotFoundError>::encode(const id::NotFoundError &value) {
  Json out = Json::object();
  out["_tag"] = id::NotFoundError::type;
  out["identity"] = value.identity;
  return out;
}

id::SignInRequiredError Codec<id::SignInRequiredError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  identity::requireTag(fields, id::SignInRequiredError::type);
  id::SignInRequiredError out;
  out.identity = fields.required<std::string>("identity");
  out.name = fields.required<std::string>("name");
  out.reason = fields.optional<std::string>("reason");
  return out;
}

Json Codec<id::SignInRequiredError>::encode(const id::SignInRequiredError &value) {
  Json out = Json::object();
  out["_tag"] = id::SignInRequiredError::type;
  out["identity"] = value.identity;
  out["name"] = value.name;
  put(out, "reason", value.reason);
  return out;
}

id::TokenError Codec<id::TokenError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  identity::requireTag(fields, id::TokenError::type);
  id::TokenError out;
  out.identity = fields.required<std::string>("identity");
  out.name = fields.required<std::string>("name");
  out.detail = fields.required<std::string>("detail");
  return out;
}

Json Codec<id::TokenError>::encode(const id::TokenError &value) {
  Json out = Json::object();
  out["_tag"] = id::TokenError::type;
  out["identity"] = value.identity;
  out["name"] = value.name;
  out["detail"] = value.detail;
  return out;
}

}  // namespace lazycode::schema
