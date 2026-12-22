#include "schema/automation.hpp"

#include <cctype>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <regex>
#include <stdexcept>

#include "schema/identifier.hpp"

namespace lazycode::schema::automation {
namespace {

bool isJsSpace(uint32_t code) {
  if (code == 0x09 || code == 0x0A || code == 0x0B || code == 0x0C || code == 0x0D || code == 0x20) return true;
  if (code == 0xA0 || code == 0x1680 || code == 0x2028 || code == 0x2029 || code == 0x202F || code == 0x205F ||
      code == 0x3000 || code == 0xFEFF)
    return true;
  return code >= 0x2000 && code <= 0x200A;
}

// JS /\S/: at least one code point that is not whitespace.
bool hasNonSpace(std::string_view text) {
  size_t index = 0;
  while (index < text.size()) {
    const auto lead = static_cast<unsigned char>(text[index]);
    uint32_t code = lead;
    size_t length = 1;
    if (lead >= 0xF0) {
      length = 4;
      code = lead & 0x07u;
    } else if (lead >= 0xE0) {
      length = 3;
      code = lead & 0x0Fu;
    } else if (lead >= 0xC0) {
      length = 2;
      code = lead & 0x1Fu;
    }
    if (length > 1) {
      if (index + length > text.size()) return true;
      for (size_t offset = 1; offset < length; offset++) {
        const auto next = static_cast<unsigned char>(text[index + offset]);
        if ((next & 0xC0) != 0x80) return true;
        code = (code << 6) | (next & 0x3Fu);
      }
    }
    if (!isJsSpace(code)) return true;
    index += length;
  }
  return false;
}

void requireNonEmpty(std::string_view text, ObjectDecoder &fields, std::string_view key) {
  if (text.empty()) fields.fail(key, "expected a non-empty string");
}

std::optional<Json> optionalJson(ObjectDecoder &fields, std::string_view key) {
  if (!fields.has(key)) return std::nullopt;
  return Codec<Json>::decode(fields.value().at(std::string(key)));
}

void rejectExcess(ObjectDecoder &fields, std::initializer_list<std::string_view> allowed) {
  for (const auto &[key, ignored] : fields.value().items()) {
    (void)ignored;
    bool known = false;
    for (const std::string_view name : allowed) known = known || key == name;
    if (!known) fields.fail(key, "unexpected property");
  }
}

automation::Target decodeTarget(const Json &value) {
  ObjectDecoder fields(value);
  if (!fields.value().is_object()) fields.failHere("expected an object");
  const bool hasSession = fields.has("session");
  const bool hasSubagent = fields.has("subagent");
  if (hasSession && !hasSubagent) {
    rejectExcess(fields, {"session"});
    automation::SessionTarget out;
    out.session = fields.required<std::string>("session");
    if (!session_id::isValid(out.session)) fields.fail("session", "expected a ses session id");
    return out;
  }
  if (hasSubagent && !hasSession) {
    rejectExcess(fields, {"subagent", "model"});
    automation::SubagentTarget out;
    out.subagent = fields.required<std::string>("subagent");
    out.model = fields.optional<std::string>("model");
    if (out.model && !automation::isValidModelRef(*out.model)) fields.fail("model", "expected provider/model[#variant]");
    return out;
  }
  fields.failHere("expected { session } or { subagent, model? }");
}

automation::SendTarget decodeSendTarget(const Json &value) {
  ObjectDecoder fields(value);
  if (!fields.value().is_object()) fields.failHere("expected an object");
  rejectExcess(fields, {"subagent", "model"});
  automation::SendTarget out;
  out.subagent = fields.required<std::string>("subagent");
  if (!hasNonSpace(out.subagent)) fields.fail("subagent", "expected a non-empty agent id");
  out.model = fields.optional<std::string>("model");
  if (out.model && !automation::isValidModelRef(*out.model)) fields.fail("model", "expected provider/model[#variant]");
  return out;
}

automation::Send decodeSend(const Json &value) {
  ObjectDecoder fields(value);
  if (!fields.value().is_object()) fields.failHere("expected an object");
  rejectExcess(fields, {"prompt", "to"});
  automation::Send out;
  out.prompt = fields.required<std::string>("prompt");
  if (!hasNonSpace(out.prompt)) fields.fail("prompt", "expected a non-empty prompt");
  if (fields.has("to")) out.to = decodeSendTarget(fields.value().at("to"));
  return out;
}

automation::Trigger decodeTrigger(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "at") {
    automation::At out;
    out.at = fields.required<std::string>("at");
    out.tz = fields.optional<std::string>("tz");
    return out;
  }
  if (type == "every") {
    automation::Every out;
    out.every = fields.required<std::string>("every");
    out.tz = fields.optional<std::string>("tz");
    return out;
  }
  if (type == "cron") {
    automation::Cron out;
    out.cron = fields.required<std::string>("cron");
    out.tz = fields.optional<std::string>("tz");
    return out;
  }
  if (type == "event") {
    automation::Event out;
    out.server = fields.required<std::string>("server");
    requireNonEmpty(out.server, fields, "server");
    out.event = fields.required<std::string>("event");
    requireNonEmpty(out.event, fields, "event");
    out.args = fields.optional<std::map<std::string, Json>>("args");
    return out;
  }
  fields.fail("type", "unknown trigger type");
}

automation::Action decodeAction(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "prompt") {
    automation::PromptAction out;
    out.prompt = fields.required<std::string>("prompt");
    out.to = decodeTarget(fields.required<Json>("to"));
    return out;
  }
  if (type == "code") {
    automation::CodeAction out;
    out.code = fields.required<std::string>("code");
    out.args = optionalJson(fields, "args");
    return out;
  }
  if (type == "shell") {
    automation::ShellAction out;
    out.command = fields.required<std::string>("command");
    requireNonEmpty(out.command, fields, "command");
    return out;
  }
  fields.fail("type", "unknown action type");
}

automation::ActionInput decodeActionInput(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "prompt") {
    automation::PromptActionInput out;
    out.prompt = fields.required<std::string>("prompt");
    if (out.prompt.empty()) fields.fail("prompt", "expected at least one character");
    out.to = fields.optional<automation::Target>("to");
    return out;
  }
  if (type == "code") {
    automation::CodeActionInput out;
    out.code = fields.required<std::string>("code");
    if (out.code.empty()) fields.fail("code", "expected at least one character");
    out.args = optionalJson(fields, "args");
    return out;
  }
  if (type == "shell") {
    automation::ShellActionInput out;
    out.command = fields.required<std::string>("command");
    requireNonEmpty(out.command, fields, "command");
    return out;
  }
  fields.fail("type", "unknown action type");
}

automation::StringOrFalse decodeStringOrFalse(const Json &value) {
  if (value.is_boolean()) {
    if (!value.get<bool>()) return false;
    detail::mismatch("a string or false", value);
  }
  return Codec<std::string>::decode(value);
}

void decodeRequestFields(ObjectDecoder &fields, automation::Trigger &trigger, automation::ActionInput &action,
                         std::optional<std::string> &expires, std::optional<std::string> &timeout,
                         std::optional<Json> &state) {
  trigger = fields.required<automation::Trigger>("trigger");
  action = fields.required<automation::ActionInput>("action");
  expires = fields.optional<std::string>("expires");
  timeout = fields.optional<std::string>("timeout");
  state = optionalJson(fields, "state");
}

void encodeRequestFields(Json &out, const automation::Trigger &trigger, const automation::ActionInput &action,
                         const std::optional<std::string> &expires, const std::optional<std::string> &timeout,
                         const std::optional<Json> &state) {
  out["trigger"] = encodeValue(trigger);
  out["action"] = encodeValue(action);
  put(out, "expires", expires);
  put(out, "timeout", timeout);
  if (state) out["state"] = *state;
}

}  // namespace

bool isValidID(std::string_view value) { return value.starts_with("aut_"); }

ID createID() { return "aut_" + identifier::ascending(); }

std::optional<double> durationMillis(std::string_view value) {
  std::string text(value);
  const size_t first = text.find_first_not_of(" \t\r\n");
  const size_t last = text.find_last_not_of(" \t\r\n");
  if (first == std::string::npos) return std::nullopt;
  text = text.substr(first, last - first + 1);
  if (text == "Infinity") return std::numeric_limits<double>::infinity();
  if (text == "-Infinity") return -std::numeric_limits<double>::infinity();
  if (text == "NaN") return std::numeric_limits<double>::quiet_NaN();

  static const std::regex pattern(R"(^([+-]?[0-9]+(?:\.[0-9]+)?)\s*([A-Za-z]+)$)");
  std::smatch match;
  if (!std::regex_match(text, match, pattern)) return std::nullopt;
  const double amount = std::stod(match[1].str());
  std::string unit = match[2].str();
  for (char &letter : unit) letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
  double factor = 0;
  if (unit == "nanos" || unit == "nano" || unit == "nanosecond" || unit == "nanoseconds") factor = 1e-6;
  else if (unit == "micros" || unit == "micro" || unit == "microsecond" || unit == "microseconds") factor = 1e-3;
  else if (unit == "millis" || unit == "milli" || unit == "millisecond" || unit == "milliseconds") factor = 1;
  else if (unit == "seconds" || unit == "second") factor = 1000;
  else if (unit == "minutes" || unit == "minute") factor = 60 * 1000;
  else if (unit == "hours" || unit == "hour") factor = 60 * 60 * 1000;
  else if (unit == "days" || unit == "day") factor = 24 * 60 * 60 * 1000;
  else if (unit == "weeks" || unit == "week") factor = 7 * 24 * 60 * 60 * 1000;
  else return std::nullopt;
  return amount * factor;
}

bool isValidModelRef(std::string_view value) {
  static const std::regex pattern(R"(^[^/#]+/[^#]+(?:#[^#]+)?$)");
  return std::regex_match(std::string(value), pattern);
}

std::string_view toString(Status value) {
  switch (value) {
    case Status::active: return "active";
    case Status::paused: return "paused";
    case Status::done: return "done";
  }
  return "active";
}

std::optional<Status> statusFromString(std::string_view value) {
  if (value == "active") return Status::active;
  if (value == "paused") return Status::paused;
  if (value == "done") return Status::done;
  return std::nullopt;
}

std::string_view toString(Outcome value) {
  switch (value) {
    case Outcome::fired: return "fired";
    case Outcome::late: return "late";
    case Outcome::skipped: return "skipped";
    case Outcome::disabled: return "disabled";
    case Outcome::failed: return "failed";
    case Outcome::expired: return "expired";
  }
  return "fired";
}

std::optional<Outcome> outcomeFromString(std::string_view value) {
  if (value == "fired") return Outcome::fired;
  if (value == "late") return Outcome::late;
  if (value == "skipped") return Outcome::skipped;
  if (value == "disabled") return Outcome::disabled;
  if (value == "failed") return Outcome::failed;
  if (value == "expired") return Outcome::expired;
  return std::nullopt;
}

session_id::SessionID runSessionID(const ID &id, int64_t run) { return "ses_" + id + "_" + std::to_string(run); }

bool isRunSession(std::string_view sessionID) { return sessionID.starts_with("ses_aut_"); }

Result<std::optional<CodeResult>, DecodeError> decodeCodeResult(const Json &value) {
  try {
    if (value.is_null()) return Result<std::optional<CodeResult>, DecodeError>::ok(std::nullopt);
    ObjectDecoder fields(value);
    if (!value.is_object()) fields.failHere("expected an object");
    rejectExcess(fields, {"state", "done", "send"});
    CodeResult out;
    out.state = optionalJson(fields, "state");
    out.done = fields.optional<bool>("done");
    if (fields.has("send")) out.send = decodeSend(fields.value().at("send"));
    return Result<std::optional<CodeResult>, DecodeError>::ok(out);
  } catch (const DecodeFailure &failure) {
    return Result<std::optional<CodeResult>, DecodeError>::err(failure.error);
  }
}

}  // namespace lazycode::schema::automation

namespace lazycode::schema {
namespace auto_ = automation;

auto_::Trigger Codec<auto_::Trigger>::decode(const Json &value) { return auto_::decodeTrigger(value); }

Json Codec<auto_::Trigger>::encode(const auto_::Trigger &value) {
  Json out = Json::object();
  std::visit(
      [&out](const auto &trigger) {
        using T = std::decay_t<decltype(trigger)>;
        if constexpr (std::is_same_v<T, auto_::At>) {
          out["type"] = "at";
          out["at"] = trigger.at;
          put(out, "tz", trigger.tz);
        } else if constexpr (std::is_same_v<T, auto_::Every>) {
          out["type"] = "every";
          out["every"] = trigger.every;
          put(out, "tz", trigger.tz);
        } else if constexpr (std::is_same_v<T, auto_::Cron>) {
          out["type"] = "cron";
          out["cron"] = trigger.cron;
          put(out, "tz", trigger.tz);
        } else {
          out["type"] = "event";
          out["server"] = trigger.server;
          out["event"] = trigger.event;
          put(out, "args", trigger.args);
        }
      },
      value);
  return out;
}

auto_::Target Codec<auto_::Target>::decode(const Json &value) { return auto_::decodeTarget(value); }

Json Codec<auto_::Target>::encode(const auto_::Target &value) {
  Json out = Json::object();
  std::visit(
      [&out](const auto &target) {
        using T = std::decay_t<decltype(target)>;
        if constexpr (std::is_same_v<T, auto_::SessionTarget>) {
          out["session"] = target.session;
        } else {
          out["subagent"] = target.subagent;
          put(out, "model", target.model);
        }
      },
      value);
  return out;
}

auto_::Action Codec<auto_::Action>::decode(const Json &value) { return auto_::decodeAction(value); }

Json Codec<auto_::Action>::encode(const auto_::Action &value) {
  Json out = Json::object();
  std::visit(
      [&out](const auto &action) {
        using T = std::decay_t<decltype(action)>;
        if constexpr (std::is_same_v<T, auto_::PromptAction>) {
          out["type"] = "prompt";
          out["prompt"] = action.prompt;
          out["to"] = encodeValue(action.to);
        } else if constexpr (std::is_same_v<T, auto_::CodeAction>) {
          out["type"] = "code";
          out["code"] = action.code;
          if (action.args) out["args"] = *action.args;
        } else {
          out["type"] = "shell";
          out["command"] = action.command;
        }
      },
      value);
  return out;
}

auto_::Status Codec<auto_::Status>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = auto_::statusFromString(text);
  if (!parsed) detail::mismatch("an automation status", value);
  return *parsed;
}

Json Codec<auto_::Status>::encode(auto_::Status value) { return std::string(auto_::toString(value)); }

auto_::Outcome Codec<auto_::Outcome>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = auto_::outcomeFromString(text);
  if (!parsed) detail::mismatch("an automation outcome", value);
  return *parsed;
}

Json Codec<auto_::Outcome>::encode(auto_::Outcome value) { return std::string(auto_::toString(value)); }

auto_::Info Codec<auto_::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  auto_::Info out;
  out.id = fields.required<std::string>("id");
  if (!auto_::isValidID(out.id)) fields.fail("id", "expected an aut automation id");
  out.name = fields.required<std::string>("name");
  out.projectID = fields.required<std::string>("projectID");
  const auto sessionID = fields.optional<std::string>("sessionID");
  if (sessionID) {
    if (!session_id::isValid(*sessionID)) fields.fail("sessionID", "expected a ses session id");
    out.sessionID = *sessionID;
  }
  out.directory = fields.required<std::string>("directory");
  out.trigger = fields.required<auto_::Trigger>("trigger");
  out.tz = fields.required<std::string>("tz");
  out.action = fields.required<auto_::Action>("action");
  out.expires = fields.optional<double>("expires");
  out.status = fields.required<auto_::Status>("status");
  out.nextDueAt = fields.optional<double>("nextDueAt");
  out.runCount = fields.required<int64_t>("runCount");
  if (out.runCount < 0) fields.fail("runCount", "expected a non-negative integer");
  out.lastRunAt = fields.optional<double>("lastRunAt");
  out.lastOutcome = fields.optional<auto_::Outcome>("lastOutcome");
  out.lastOutput = fields.optional<std::string>("lastOutput");
  out.timeout = fields.optional<std::string>("timeout");
  out.running = fields.optional<bool>("running");
  out.state = auto_::optionalJson(fields, "state");
  const Json time = fields.required<Json>("time");
  ObjectDecoder timeFields(time);
  out.time.created = timeFields.required<double>("created");
  out.time.updated = timeFields.required<double>("updated");
  return out;
}

Json Codec<auto_::Info>::encode(const auto_::Info &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["name"] = value.name;
  out["projectID"] = value.projectID;
  put(out, "sessionID", value.sessionID);
  out["directory"] = value.directory;
  out["trigger"] = encodeValue(value.trigger);
  out["tz"] = value.tz;
  out["action"] = encodeValue(value.action);
  put(out, "expires", value.expires);
  out["status"] = auto_::toString(value.status);
  put(out, "nextDueAt", value.nextDueAt);
  out["runCount"] = value.runCount;
  put(out, "lastRunAt", value.lastRunAt);
  put(out, "lastOutcome", value.lastOutcome);
  put(out, "lastOutput", value.lastOutput);
  put(out, "timeout", value.timeout);
  put(out, "running", value.running);
  if (value.state) out["state"] = *value.state;
  out["time"] = Json{{"created", value.time.created}, {"updated", value.time.updated}};
  return out;
}

auto_::ActionInput Codec<auto_::ActionInput>::decode(const Json &value) { return auto_::decodeActionInput(value); }

Json Codec<auto_::ActionInput>::encode(const auto_::ActionInput &value) {
  Json out = Json::object();
  std::visit(
      [&out](const auto &action) {
        using T = std::decay_t<decltype(action)>;
        if constexpr (std::is_same_v<T, auto_::PromptActionInput>) {
          out["type"] = "prompt";
          out["prompt"] = action.prompt;
          put(out, "to", action.to);
        } else if constexpr (std::is_same_v<T, auto_::CodeActionInput>) {
          out["type"] = "code";
          out["code"] = action.code;
          if (action.args) out["args"] = *action.args;
        } else {
          out["type"] = "shell";
          out["command"] = action.command;
        }
      },
      value);
  return out;
}

auto_::Request Codec<auto_::Request>::decode(const Json &value) {
  ObjectDecoder fields(value);
  auto_::Request out;
  out.name = fields.required<std::string>("name");
  if (out.name.empty()) fields.fail("name", "expected at least one character");
  auto_::decodeRequestFields(fields, out.trigger, out.action, out.expires, out.timeout, out.state);
  return out;
}

Json Codec<auto_::Request>::encode(const auto_::Request &value) {
  Json out = Json::object();
  out["name"] = value.name;
  auto_::encodeRequestFields(out, value.trigger, value.action, value.expires, value.timeout, value.state);
  return out;
}

auto_::CreateInput Codec<auto_::CreateInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  auto_::CreateInput out;
  const auto sessionID = fields.optional<std::string>("sessionID");
  if (sessionID) {
    if (!session_id::isValid(*sessionID)) fields.fail("sessionID", "expected a ses session id");
    out.sessionID = *sessionID;
  }
  out.directory = fields.optional<std::string>("directory");
  out.name = fields.required<std::string>("name");
  if (out.name.empty()) fields.fail("name", "expected at least one character");
  auto_::decodeRequestFields(fields, out.trigger, out.action, out.expires, out.timeout, out.state);
  return out;
}

Json Codec<auto_::CreateInput>::encode(const auto_::CreateInput &value) {
  Json out = Json::object();
  put(out, "sessionID", value.sessionID);
  put(out, "directory", value.directory);
  out["name"] = value.name;
  auto_::encodeRequestFields(out, value.trigger, value.action, value.expires, value.timeout, value.state);
  return out;
}

auto_::Update Codec<auto_::Update>::decode(const Json &value) {
  ObjectDecoder fields(value);
  auto_::Update out;
  out.name = fields.optional<std::string>("name");
  if (out.name && out.name->empty()) fields.fail("name", "expected at least one character");
  out.trigger = fields.optional<auto_::Trigger>("trigger");
  out.action = fields.optional<auto_::ActionInput>("action");
  if (fields.has("expires")) out.expires = auto_::decodeStringOrFalse(fields.value().at("expires"));
  if (fields.has("timeout")) out.timeout = auto_::decodeStringOrFalse(fields.value().at("timeout"));
  out.state = auto_::optionalJson(fields, "state");
  return out;
}

Json Codec<auto_::Update>::encode(const auto_::Update &value) {
  Json out = Json::object();
  put(out, "name", value.name);
  put(out, "trigger", value.trigger);
  put(out, "action", value.action);
  if (value.expires) {
    std::visit([&out](const auto &item) { out["expires"] = item; }, *value.expires);
  }
  if (value.timeout) {
    std::visit([&out](const auto &item) { out["timeout"] = item; }, *value.timeout);
  }
  if (value.state) out["state"] = *value.state;
  return out;
}

auto_::UpdateInput Codec<auto_::UpdateInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  auto_::UpdateInput out;
  out.id = fields.required<std::string>("id");
  if (!auto_::isValidID(out.id)) fields.fail("id", "expected an aut automation id");
  out.name = fields.optional<std::string>("name");
  if (out.name && out.name->empty()) fields.fail("name", "expected at least one character");
  out.trigger = fields.optional<auto_::Trigger>("trigger");
  out.action = fields.optional<auto_::ActionInput>("action");
  if (fields.has("expires")) out.expires = auto_::decodeStringOrFalse(fields.value().at("expires"));
  if (fields.has("timeout")) out.timeout = auto_::decodeStringOrFalse(fields.value().at("timeout"));
  out.state = auto_::optionalJson(fields, "state");
  return out;
}

Json Codec<auto_::UpdateInput>::encode(const auto_::UpdateInput &value) {
  Json out = Json::object();
  out["id"] = value.id;
  put(out, "name", value.name);
  put(out, "trigger", value.trigger);
  put(out, "action", value.action);
  if (value.expires) {
    std::visit([&out](const auto &item) { out["expires"] = item; }, *value.expires);
  }
  if (value.timeout) {
    std::visit([&out](const auto &item) { out["timeout"] = item; }, *value.timeout);
  }
  if (value.state) out["state"] = *value.state;
  return out;
}

}  // namespace lazycode::schema
