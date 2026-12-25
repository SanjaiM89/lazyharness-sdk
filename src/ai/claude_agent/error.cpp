#include "ai/claude_agent/error.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <utility>

namespace lazycode::ai::claude_agent::error {

namespace {

using Json = schema::Json;

std::string replaceAll(std::string value, const std::string &from, const std::string &to) {
  if (from.empty()) return value;
  size_t position = 0;
  while ((position = value.find(from, position)) != std::string::npos) {
    value.replace(position, from.size(), to);
    position += to.size();
  }
  return value;
}

std::optional<std::string> stringField(const Json &object, const char *key) {
  if (!object.is_object()) return std::nullopt;
  const auto found = object.find(key);
  if (found == object.end() || !found->is_string()) return std::nullopt;
  return found->get<std::string>();
}

bool truthy(const Json *value) {
  if (value == nullptr) return false;
  if (value->is_null()) return false;
  if (value->is_boolean()) return value->get<bool>();
  if (value->is_string()) return !value->get<std::string>().empty();
  if (value->is_number()) return value->get<double>() != 0;
  return true;
}

const Json *field(const Json &object, const char *key) {
  if (!object.is_object()) return nullptr;
  const auto found = object.find(key);
  return found == object.end() ? nullptr : &*found;
}

std::optional<int64_t> intField(const Json &object, const char *key) {
  if (!object.is_object()) return std::nullopt;
  const auto found = object.find(key);
  if (found == object.end() || !found->is_number()) return std::nullopt;
  const double value = found->get<double>();
  if (!std::isfinite(value)) return std::nullopt;
  return static_cast<int64_t>(value);
}

}  // namespace

int64_t defaultNowMillis() {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

std::string defaultFormatLocal(int64_t epochMillis) {
  const std::time_t seconds = static_cast<std::time_t>(epochMillis / 1000);
  std::tm local{};
  localtime_r(&seconds, &local);
  char zone[32] = "";
  std::strftime(zone, sizeof(zone), "%Z", &local);
  const int hour24 = local.tm_hour;
  const int hour12 = hour24 % 12 == 0 ? 12 : hour24 % 12;
  const char *suffix = hour24 < 12 ? "AM" : "PM";
  char out[96];
  std::snprintf(out, sizeof(out), "%d/%d/%d, %d:%02d:%02d %s %s", local.tm_mon + 1, local.tm_mday,
                local.tm_year + 1900, hour12, local.tm_min, local.tm_sec, suffix, zone);
  return out;
}

Driver::Driver(Options options) : options_(std::move(options)) {
  if (!options_.now) options_.now = defaultNowMillis;
  if (!options_.formatLocal) options_.formatLocal = defaultFormatLocal;
}

std::optional<Failure> Driver::operator()(const Json &message) {
  if (!message.is_object()) return std::nullopt;
  const std::optional<std::string> type = stringField(message, "type");

  if (type == std::optional<std::string>("rate_limit_event")) {
    const Json *info = field(message, "rate_limit_info");
    if (info != nullptr && info->is_object() && stringField(*info, "status") == std::optional<std::string>("rejected"))
      rejected_ = *info;
    else
      rejected_.reset();
  }

  if (type == std::optional<std::string>("assistant")) {
    const auto parent = message.find("parent_tool_use_id");
    const bool topLevel = parent != message.end() && parent->is_null();
    const Json *error = field(message, "error");
    if (topLevel && truthy(error)) {
      if (const auto code = stringField(message, "error")) code_ = code;
    }
  }

  if (!type || *type != "result") return std::nullopt;

  const std::optional<std::string> subtype = stringField(message, "subtype");
  const bool success = subtype == std::optional<std::string>("success");
  std::optional<int64_t> status;
  if (success) {
    const Json *raw = field(message, "api_error_status");
    if (raw != nullptr && raw->is_number()) {
      const double value = raw->get<double>();
      if (std::isfinite(value)) status = static_cast<int64_t>(value);
    }
  }
  const bool httpError = status.has_value() && *status >= 400;
  if (success && !truthy(field(message, "is_error")) && !httpError) return std::nullopt;

  std::string result;
  if (success) {
    result = stringField(message, "result").value_or("");
  } else {
    const Json *errors = field(message, "errors");
    if (errors != nullptr && errors->is_array()) {
      bool first = true;
      for (const auto &item : *errors) {
        if (!first) result += "\n";
        first = false;
        if (item.is_string()) result += item.get<std::string>();
      }
    }
  }
  result = replaceAll(std::move(result), "Please run /login", "Run `claude auth login` in a terminal");

  const std::string failure =
      status.has_value() && *status >= 500
          ? (*status == 529 ? std::string("Anthropic is overloaded (529).") : "Anthropic returned HTTP " + std::to_string(*status) + ".") +
                " Claude Code exhausted its retries. Try again shortly."
          : result;
  const bool limited =
      (code_ && *code_ == "rate_limit") || (rejected_.has_value() && status == std::optional<int64_t>(429));

  std::string window;
  if (rejected_) {
    if (const auto rateLimitType = stringField(*rejected_, "rateLimitType")) {
      window = replaceAll(*rateLimitType, "_", " ");
    }
  }
  const std::string limit =
      limited && failure.empty()
          ? "Claude Code subscription limit reached" + (window.empty() ? std::string() : " (" + window + ")") + "."
          : failure;

  const std::optional<int64_t> resetsAt = rejected_ ? intField(*rejected_, "resetsAt") : std::nullopt;
  const bool hasReset = resetsAt.has_value() && *resetsAt != 0;
  const std::string reset =
      limited && hasReset ? " Resets at " + options_.formatLocal(*resetsAt * 1000) + "." : "";
  const std::string text = limit + reset;

  std::optional<int64_t> retryAfterMs;
  if (limited && hasReset) {
    const double wait = std::ceil(static_cast<double>(*resetsAt) * 1000.0 - static_cast<double>(options_.now()));
    retryAfterMs = wait > 0 ? static_cast<int64_t>(wait) : 0;
  }

  std::optional<std::string> body;
  if (limited && rejected_) body = rejected_->dump();

  if (!text.empty()) return Failure{text, limited, retryAfterMs, body};
  if (status.has_value() && *status != 0)
    return Failure{"Claude Code could not finish its reply (HTTP " + std::to_string(*status) + ")", limited, std::nullopt,
                   std::nullopt};
  return Failure{"Claude Code could not finish its reply", limited, std::nullopt, std::nullopt};
}

Driver make(Options options) { return Driver(std::move(options)); }

}  // namespace lazycode::ai::claude_agent::error
