#include "schema/machine.hpp"

#include <cctype>

namespace lazycode::schema::machine {

bool isValidName(std::string_view value) {
  if (value.size() < 2 || value.size() > 63) return false;
  if (value[0] < 'a' || value[0] > 'z') return false;
  for (const char letter : value) {
    const bool ok = (letter >= 'a' && letter <= 'z') || (letter >= '0' && letter <= '9') || letter == '-';
    if (!ok) return false;
  }
  return value != "local";
}

bool isValidVersion(std::string_view value) {
  int parts = 0;
  size_t index = 0;
  while (index <= value.size()) {
    const size_t dot = value.find('.', index);
    const std::string_view part = value.substr(index, dot == std::string_view::npos ? std::string_view::npos : dot - index);
    if (part.empty()) return false;
    if (part.size() > 1 && part[0] == '0') return false;
    for (const char digit : part) {
      if (digit < '0' || digit > '9') return false;
    }
    parts++;
    if (dot == std::string_view::npos) break;
    index = dot + 1;
  }
  return parts == 3;
}

std::string_view toString(UpdateMode value) { return value == UpdateMode::drain ? "drain" : "force"; }

std::string_view toString(UpdateState value) {
  switch (value) {
    case UpdateState::downloading: return "downloading";
    case UpdateState::draining: return "draining";
    case UpdateState::restarting: return "restarting";
    case UpdateState::upToDate: return "up-to-date";
  }
  return "downloading";
}

namespace {

bool isRelayIpv4(const std::string &host) {
  int parts = 0;
  size_t index = 0;
  while (index <= host.size()) {
    const size_t dot = host.find('.', index);
    const std::string part = host.substr(index, dot == std::string::npos ? std::string::npos : dot - index);
    if (part.empty() || part.size() > 3) return false;
    for (const char digit : part) {
      if (!std::isdigit(static_cast<unsigned char>(digit))) return false;
    }
    const int number = std::stoi(part);
    if (number > 255) return false;
    parts++;
    if (dot == std::string::npos) break;
    index = dot + 1;
  }
  return parts == 4;
}

bool isRelayLabel(const std::string &label) {
  if (label.empty() || label.size() > 63) return false;
  const auto alphaNumeric = [](char letter) { return std::isalnum(static_cast<unsigned char>(letter)) != 0; };
  if (!alphaNumeric(label.front()) || !alphaNumeric(label.back())) return false;
  for (const char letter : label) {
    if (!alphaNumeric(letter) && letter != '-') return false;
  }
  return true;
}

bool isRelayNumericTld(const std::string &label) {
  if (label.empty()) return false;
  if (label.size() > 2 && label[0] == '0' && (label[1] == 'x' || label[1] == 'X')) {
    for (size_t index = 2; index < label.size(); index++) {
      if (!std::isxdigit(static_cast<unsigned char>(label[index]))) return false;
    }
    return true;
  }
  for (const char digit : label) {
    if (!std::isdigit(static_cast<unsigned char>(digit))) return false;
  }
  return true;
}

bool isRelayHost(const std::string &host) {
  if (host.empty()) return false;
  if (isRelayIpv4(host)) return true;
  std::string domain = host;
  if (domain.back() == '.') domain.pop_back();
  if (domain.empty() || domain.size() > 253) return false;
  std::vector<std::string> labels;
  size_t index = 0;
  while (index <= domain.size()) {
    const size_t dot = domain.find('.', index);
    labels.push_back(domain.substr(index, dot == std::string::npos ? std::string::npos : dot - index));
    if (dot == std::string::npos) break;
    index = dot + 1;
  }
  for (const auto &label : labels) {
    if (!isRelayLabel(label)) return false;
  }
  return !isRelayNumericTld(labels.back());
}

bool isRelayPort(const std::string &port) {
  if (port.empty()) return false;
  for (const char digit : port) {
    if (!std::isdigit(static_cast<unsigned char>(digit))) return false;
  }
  const long parsed = std::stol(port);
  return parsed >= 1 && parsed <= 65535;
}

bool isRelayAuthority(const std::string &authority) {
  if (authority.empty() || authority.find('@') != std::string::npos) return false;
  if (authority.front() == '[') {
    const size_t close = authority.find(']');
    if (close == std::string::npos) return false;
    const std::string tail = authority.substr(close + 1);
    if (tail.empty()) return true;
    if (tail.front() != ':') return false;
    return isRelayPort(tail.substr(1));
  }
  const size_t colon = authority.rfind(':');
  if (colon == std::string::npos) return isRelayHost(authority);
  return isRelayHost(authority.substr(0, colon)) && isRelayPort(authority.substr(colon + 1));
}

}  // namespace

bool isRelayUrl(std::string_view value) {
  if (value.empty()) return false;
  for (const char letter : value) {
    const auto code = static_cast<unsigned char>(letter);
    if (code <= 0x20 || code == 0x7f || letter == '\\') return false;
  }
  std::string_view rest;
  if (value.starts_with("https://")) {
    rest = value.substr(8);
  } else if (value.starts_with("http://")) {
    rest = value.substr(7);
  } else {
    return false;
  }
  const size_t end = rest.find_first_of("/?#");
  const std::string authority(rest.substr(0, end));
  return isRelayAuthority(authority);
}

}  // namespace lazycode::schema::machine

namespace lazycode::schema {
namespace mach = machine;

mach::UpdateMode Codec<mach::UpdateMode>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "drain") return mach::UpdateMode::drain;
  if (text == "force") return mach::UpdateMode::force;
  detail::mismatch("an update mode", value);
}

Json Codec<mach::UpdateMode>::encode(mach::UpdateMode value) { return std::string(mach::toString(value)); }

mach::UpdateState Codec<mach::UpdateState>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "downloading") return mach::UpdateState::downloading;
  if (text == "draining") return mach::UpdateState::draining;
  if (text == "restarting") return mach::UpdateState::restarting;
  if (text == "up-to-date") return mach::UpdateState::upToDate;
  detail::mismatch("an update state", value);
}

Json Codec<mach::UpdateState>::encode(mach::UpdateState value) { return std::string(mach::toString(value)); }

mach::Refusal Codec<mach::Refusal>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "protocol-mismatch") {
    mach::ProtocolMismatch out;
    out.worker = fields.required<int64_t>("worker");
    out.server = fields.required<int64_t>("server");
    return out;
  }
  if (type == "protocol-error") return mach::ProtocolError{};
  fields.fail("type", "unknown refusal");
}

Json Codec<mach::Refusal>::encode(const mach::Refusal &value) {
  return std::visit(
      [](const auto &refusal) {
        using T = std::decay_t<decltype(refusal)>;
        if constexpr (std::is_same_v<T, mach::ProtocolMismatch>) {
          return Json{{"type", "protocol-mismatch"}, {"worker", refusal.worker}, {"server", refusal.server}};
        } else {
          return Json{{"type", "protocol-error"}};
        }
      },
      value);
}

mach::Transport Codec<mach::Transport>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "websocket") return mach::WebSocketTransport{};
  if (type == "iroh") {
    mach::IrohTransport out;
    if (fields.has("route")) {
      const Json route = fields.value().at("route");
      ObjectDecoder routeFields(route);
      mach::IrohTransport::Route parsed;
      const std::string path = routeFields.required<std::string>("path");
      if (path == "direct") {
        parsed.path = mach::IrohTransport::Route::Path::direct;
      } else if (path == "relayed") {
        parsed.path = mach::IrohTransport::Route::Path::relayed;
      } else {
        routeFields.fail("path", "unknown route path");
      }
      parsed.rtt = routeFields.required<double>("rtt");
      out.route = parsed;
    }
    return out;
  }
  fields.fail("type", "unknown transport");
}

Json Codec<mach::Transport>::encode(const mach::Transport &value) {
  return std::visit(
      [](const auto &transport) {
        using T = std::decay_t<decltype(transport)>;
        if constexpr (std::is_same_v<T, mach::WebSocketTransport>) {
          return Json{{"type", "websocket"}};
        } else {
          Json out = Json::object();
          out["type"] = "iroh";
          if (transport.route) {
            out["route"] = Json{
                {"path", transport.route->path == mach::IrohTransport::Route::Path::direct ? "direct" : "relayed"},
                {"rtt", transport.route->rtt}};
          }
          return out;
        }
      },
      value);
}

mach::Status Codec<mach::Status>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "unpaired") return mach::Unpaired{};
  if (type == "offline") return mach::Offline{};
  if (type == "online") {
    mach::Online out;
    out.os = fields.required<std::string>("os");
    out.arch = fields.required<std::string>("arch");
    out.version = fields.optional<std::string>("version");
    out.connection = fields.optional<mach::Transport>("connection");
    return out;
  }
  if (type == "incompatible") {
    mach::Incompatible out;
    out.reason = fields.required<mach::Refusal>("reason");
    return out;
  }
  fields.fail("type", "unknown machine status");
}

Json Codec<mach::Status>::encode(const mach::Status &value) {
  return std::visit(
      [](const auto &status) {
        using T = std::decay_t<decltype(status)>;
        if constexpr (std::is_same_v<T, mach::Unpaired>) {
          return Json{{"type", "unpaired"}};
        } else if constexpr (std::is_same_v<T, mach::Offline>) {
          return Json{{"type", "offline"}};
        } else if constexpr (std::is_same_v<T, mach::Online>) {
          Json out = Json::object();
          out["type"] = "online";
          out["os"] = status.os;
          out["arch"] = status.arch;
          put(out, "version", status.version);
          put(out, "connection", status.connection);
          return out;
        } else {
          Json out = Json::object();
          out["type"] = "incompatible";
          out["reason"] = encodeValue(status.reason);
          return out;
        }
      },
      value);
}

mach::Info Codec<mach::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mach::Info out;
  out.id = fields.required<std::string>("id");
  out.status = fields.required<mach::Status>("status");
  return out;
}

Json Codec<mach::Info>::encode(const mach::Info &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["status"] = encodeValue(value.status);
  return out;
}

mach::Reach Codec<mach::Reach>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "url") fields.fail("type", "expected url");
  mach::Reach out;
  out.url = fields.required<std::string>("url");
  return out;
}

Json Codec<mach::Reach>::encode(const mach::Reach &value) {
  return Json{{"type", "url"}, {"url", value.url}};
}

mach::InviteReach Codec<mach::InviteReach>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "url") {
    mach::Reach out;
    out.url = fields.required<std::string>("url");
    return out;
  }
  if (type == "iroh") {
    mach::IrohReach out;
    if (fields.has("relays")) {
      std::vector<mach::RelayUrl> relays = fields.required<std::vector<std::string>>("relays");
      for (const auto &relay : relays) {
        if (!mach::isRelayUrl(relay)) fields.fail("relays", "expected an http(s) relay URL");
      }
      out.relays = std::move(relays);
    }
    return out;
  }
  fields.fail("type", "unknown invite reach");
}

Json Codec<mach::InviteReach>::encode(const mach::InviteReach &value) {
  return std::visit(
      [](const auto &reach) {
        using T = std::decay_t<decltype(reach)>;
        if constexpr (std::is_same_v<T, mach::Reach>) {
          return Json{{"type", "url"}, {"url", reach.url}};
        } else {
          Json out = Json::object();
          out["type"] = "iroh";
          put(out, "relays", reach.relays);
          return out;
        }
      },
      value);
}

mach::AddPayload Codec<mach::AddPayload>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mach::AddPayload out;
  out.name = fields.required<std::string>("name");
  out.reach = fields.required<std::vector<mach::Reach>>("reach");
  out.replace = fields.optional<bool>("replace");
  return out;
}

Json Codec<mach::AddPayload>::encode(const mach::AddPayload &value) {
  Json out = Json::object();
  out["name"] = value.name;
  out["reach"] = encodeValue(value.reach);
  put(out, "replace", value.replace);
  return out;
}

mach::UpdatePayload Codec<mach::UpdatePayload>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mach::UpdatePayload out;
  out.version = fields.optional<std::string>("version");
  out.mode = fields.optional<mach::UpdateMode>("mode");
  return out;
}

Json Codec<mach::UpdatePayload>::encode(const mach::UpdatePayload &value) {
  Json out = Json::object();
  put(out, "version", value.version);
  put(out, "mode", value.mode);
  return out;
}

mach::UpdateResult Codec<mach::UpdateResult>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mach::UpdateResult out;
  out.machine = fields.required<std::string>("machine");
  out.version = fields.required<std::string>("version");
  if (!mach::isValidVersion(out.version)) fields.fail("version", "expected major.minor.patch");
  out.state = fields.required<mach::UpdateState>("state");
  out.runningProcesses = fields.optional<int64_t>("runningProcesses");
  out.activeForwards = fields.optional<int64_t>("activeForwards");
  return out;
}

Json Codec<mach::UpdateResult>::encode(const mach::UpdateResult &value) {
  Json out = Json::object();
  out["machine"] = value.machine;
  out["version"] = value.version;
  out["state"] = mach::toString(value.state);
  put(out, "runningProcesses", value.runningProcesses);
  put(out, "activeForwards", value.activeForwards);
  return out;
}

mach::Invite Codec<mach::Invite>::decode(const Json &value) {
  ObjectDecoder fields(value);
  mach::Invite out;
  out.name = fields.required<std::string>("name");
  out.join = fields.required<std::string>("join");
  out.expires = fields.required<int64_t>("expires");
  out.reach = fields.required<std::vector<mach::InviteReach>>("reach");
  return out;
}

Json Codec<mach::Invite>::encode(const mach::Invite &value) {
  Json out = Json::object();
  out["name"] = value.name;
  out["join"] = value.join;
  out["expires"] = value.expires;
  out["reach"] = encodeValue(value.reach);
  return out;
}

}  // namespace lazycode::schema
