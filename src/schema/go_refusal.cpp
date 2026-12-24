#include "schema/go_refusal.hpp"

#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <nlohmann/json.hpp>

namespace lazycode::schema::go_refusal {
namespace {

using Json = nlohmann::json;

char lower(char value) { return static_cast<char>(std::tolower(static_cast<unsigned char>(value))); }

std::string toLower(std::string value) {
  for (char &c : value) c = lower(c);
  return value;
}

bool isWordChar(char value) {
  return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') || (value >= '0' && value <= '9') ||
         value == '_';
}

bool validWorkspace(const std::string &value) {
  // /^(?:org|wrk)_[\w-]+$/
  const bool prefix = value.starts_with("org_") || value.starts_with("wrk_");
  if (!prefix || value.size() <= 4) return false;
  for (size_t index = 4; index < value.size(); index++) {
    if (!isWordChar(value[index]) && value[index] != '-') return false;
  }
  return true;
}

std::optional<Reason> reasonFromString(const std::string &value) {
  if (value == "none") return Reason::none;
  if (value == "upcoming") return Reason::upcoming;
  if (value == "lapsed") return Reason::lapsed;
  if (value == "paused") return Reason::paused;
  if (value == "ended") return Reason::ended;
  return std::nullopt;
}

std::optional<FundingSource> sourceFromString(const std::string &value) {
  if (value == "go_balance") return FundingSource::go_balance;
  if (value == "balance") return FundingSource::balance;
  return std::nullopt;
}

// Optional string that is dropped when the value is not a string.
std::optional<std::string> lenientString(const Json &object, const char *key) {
  const auto found = object.find(key);
  if (found == object.end() || !found->is_string()) return std::nullopt;
  return found->get<std::string>();
}

template <class T, class Convert>
std::optional<T> lenientConverted(const Json &object, const char *key, Convert convert) {
  const auto text = lenientString(object, key);
  if (!text) return std::nullopt;
  return convert(*text);
}

std::optional<Action> lenientAction(const Json &object, const char *key) {
  const auto found = object.find(key);
  if (found == object.end() || !found->is_object()) return std::nullopt;
  const auto kind = found->find("kind");
  const auto url = found->find("url");
  if (kind == found->end() || !kind->is_string() || url == found->end() || !url->is_string()) return std::nullopt;
  const auto parsed = actionKindFromString(kind->get<std::string>());
  if (!parsed) return std::nullopt;
  return Action{*parsed, url->get<std::string>()};
}

struct Url {
  std::string protocol;
  std::string hostname;
  std::string username;
  std::string password;
  std::string href;
};

// Enough of the WHATWG URL parser for absolute http(s) URLs.
std::optional<Url> parseUrl(const std::string &value) {
  const size_t colon = value.find(':');
  if (colon == std::string::npos || colon == 0) return std::nullopt;
  for (size_t index = 0; index < colon; index++) {
    const char c = value[index];
    if (!(std::isalpha(static_cast<unsigned char>(c)) || (index > 0 && (std::isdigit(static_cast<unsigned char>(c)) ||
                                                                        c == '+' || c == '-' || c == '.'))))
      return std::nullopt;
  }
  Url url;
  url.protocol = toLower(value.substr(0, colon)) + ":";
  std::string rest = value.substr(colon + 1);
  if (!rest.starts_with("//")) {
    url.href = url.protocol + rest;
    return url;
  }
  rest = rest.substr(2);
  size_t authorityEnd = rest.find_first_of("/?#");
  if (authorityEnd == std::string::npos) authorityEnd = rest.size();
  std::string authority = rest.substr(0, authorityEnd);
  std::string tail = rest.substr(authorityEnd);
  const size_t at = authority.rfind('@');
  if (at != std::string::npos) {
    const std::string userinfo = authority.substr(0, at);
    authority = authority.substr(at + 1);
    const size_t userColon = userinfo.find(':');
    url.username = userinfo.substr(0, userColon);
    url.password = userColon == std::string::npos ? "" : userinfo.substr(userColon + 1);
  }
  const size_t portColon = authority.find(':');
  std::string host = portColon == std::string::npos ? authority : authority.substr(0, portColon);
  const std::string port = portColon == std::string::npos ? "" : authority.substr(portColon);
  for (char &c : host) c = lower(c);
  url.hostname = host;
  if (tail.empty()) tail = "/";
  if (tail.starts_with("?")) tail = "/" + tail;
  url.href = url.protocol + "//" + host + port + tail;
  return url;
}

// Any provider can send an error body, so only an action that opens OpenCode
// Console is offered.
std::optional<Action> consoleAction(const std::optional<Action> &action) {
  if (!action) return std::nullopt;
  const auto url = parseUrl(action->url);
  if (!url || url->protocol != "https:" || !url->username.empty() || !url->password.empty()) return std::nullopt;
  if (url->hostname != "opencode.ai" && !url->hostname.ends_with(".opencode.ai")) return std::nullopt;
  return Action{action->kind, url->href};
}

}  // namespace

std::string_view toString(ActionKind kind) {
  switch (kind) {
    case ActionKind::renew: return "renew";
    case ActionKind::pay: return "pay";
    case ActionKind::update_payment: return "update_payment";
    case ActionKind::resume: return "resume";
    case ActionKind::extra_usage: return "extra_usage";
    case ActionKind::upgrade: return "upgrade";
    case ActionKind::add_balance: return "add_balance";
  }
  return "renew";
}

std::optional<ActionKind> actionKindFromString(std::string_view value) {
  if (value == "renew") return ActionKind::renew;
  if (value == "pay") return ActionKind::pay;
  if (value == "update_payment") return ActionKind::update_payment;
  if (value == "resume") return ActionKind::resume;
  if (value == "extra_usage") return ActionKind::extra_usage;
  if (value == "upgrade") return ActionKind::upgrade;
  if (value == "add_balance") return ActionKind::add_balance;
  return std::nullopt;
}

std::string_view toString(Reason reason) {
  switch (reason) {
    case Reason::none: return "none";
    case Reason::upcoming: return "upcoming";
    case Reason::lapsed: return "lapsed";
    case Reason::paused: return "paused";
    case Reason::ended: return "ended";
  }
  return "none";
}

std::string_view toString(FundingSource source) {
  return source == FundingSource::go_balance ? "go_balance" : "balance";
}

std::optional<int64_t> parseDate(std::string_view value) {
  // ISO 8601: YYYY-MM-DD or YYYY-MM-DDTHH:MM:SS with optional fractional seconds and Z or +HH:MM offset
  int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0, millis = 0;
  int offsetMinutes = 0;
  const std::string text(value);
  int consumed = 0;
  if (std::sscanf(text.c_str(), "%d-%d-%d%n", &year, &month, &day, &consumed) != 3) return std::nullopt;
  if (consumed != 10) return std::nullopt;
  if (text.size() > 10) {
    if (text[10] != 'T' && text[10] != 't' && text[10] != ' ') return std::nullopt;
    int timeConsumed = 0;
    if (std::sscanf(text.c_str() + 11, "%d:%d:%d%n", &hour, &minute, &second, &timeConsumed) != 3) return std::nullopt;
    size_t position = 11 + static_cast<size_t>(timeConsumed);
    if (position < text.size() && text[position] == '.') {
      position++;
      int scale = 100;
      while (position < text.size() && std::isdigit(static_cast<unsigned char>(text[position]))) {
        millis += (text[position] - '0') * scale;
        scale /= 10;
        position++;
      }
    }
    if (position < text.size()) {
      const char zone = text[position];
      if (zone == 'Z' || zone == 'z') {
        position++;
      } else if (zone == '+' || zone == '-') {
        int zoneHour = 0, zoneMinute = 0;
        if (std::sscanf(text.c_str() + position + 1, "%d:%d", &zoneHour, &zoneMinute) < 1) return std::nullopt;
        offsetMinutes = zoneHour * 60 + zoneMinute;
        if (zone == '-') offsetMinutes = -offsetMinutes;
        position = text.size();
      } else {
        return std::nullopt;
      }
      if (position != text.size()) return std::nullopt;
    }
  }
  std::tm broken{};
  broken.tm_year = year - 1900;
  broken.tm_mon = month - 1;
  broken.tm_mday = day;
  broken.tm_hour = hour;
  broken.tm_min = minute;
  broken.tm_sec = second;
  const std::time_t seconds = timegm(&broken);
  if (seconds == static_cast<std::time_t>(-1)) return std::nullopt;
  return (static_cast<int64_t>(seconds) - static_cast<int64_t>(offsetMinutes) * 60) * 1000 + millis;
}

std::optional<Info> decode(const std::optional<std::string> &body) {
  if (!body) return std::nullopt;
  const Json parsed = Json::parse(*body, nullptr, false);
  if (parsed.is_discarded() || !parsed.is_object()) return std::nullopt;
  const auto metadata = parsed.find("metadata");
  if (metadata == parsed.end() || !metadata->is_object()) return std::nullopt;

  Info info;
  info.workspace = lenientString(*metadata, "workspace");
  if (info.workspace && !validWorkspace(*info.workspace)) info.workspace = std::nullopt;
  info.reason = lenientConverted<Reason>(*metadata, "reason", reasonFromString);
  if (const auto resumesAt = lenientString(*metadata, "resumesAt")) {
    info.resumesAt = parseDate(*resumesAt);
  }
  info.limitName = lenientString(*metadata, "limitName");
  info.product = lenientString(*metadata, "product");
  info.source = lenientConverted<FundingSource>(*metadata, "source", sourceFromString);
  info.action = consoleAction(lenientAction(*metadata, "action"));
  info.secondary = consoleAction(lenientAction(*metadata, "secondary"));
  return info;
}

std::string planName(const std::optional<std::string> &product) {
  if (product == "go-teams") return "Go Teams";
  if (product == "go-plus") return "Go Plus";
  return "Go";
}

std::string goPage(const std::optional<std::string> &workspace) {
  if (!workspace) return "https://opencode.ai/console/go";
  std::string encoded;
  constexpr char hex[] = "0123456789ABCDEF";
  for (const char c : *workspace) {
    const auto byte = static_cast<unsigned char>(c);
    if ((byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z') || (byte >= '0' && byte <= '9') || byte == '-' ||
        byte == '_' || byte == '.' || byte == '!' || byte == '~' || byte == '*' || byte == '\'' || byte == '(' ||
        byte == ')') {
      encoded.push_back(c);
    } else {
      encoded.push_back('%');
      encoded.push_back(hex[byte >> 4]);
      encoded.push_back(hex[byte & 0xf]);
    }
  }
  return "https://opencode.ai/console/" + encoded + "/go";
}

}  // namespace lazycode::schema::go_refusal
