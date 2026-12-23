#include "protocol/simulation.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace lazycode::protocol::simulation {

namespace json_rpc {

bool isValidId(const Json &value) { return value.is_string() || value.is_number() || value.is_null(); }

std::optional<Response> success(const std::optional<Id> &id, const Json &result) {
  if (!id) return std::nullopt;
  return Response{SuccessResponse{*id, result}};
}

FailureResponse failure(const std::optional<Id> &id, const std::string &message) {
  return FailureResponse{id ? *id : Json(nullptr), ErrorObject{-32000, message, std::nullopt}};
}

}  // namespace json_rpc

namespace handshake {

std::string_view toString(EndpointRole role) { return role == EndpointRole::ui ? "ui" : "backend"; }

std::optional<EndpointRole> roleFromString(std::string_view value) {
  if (value == "ui") return EndpointRole::ui;
  if (value == "backend") return EndpointRole::backend;
  return std::nullopt;
}

std::string surfaceOf(const std::optional<std::string> &surface) { return surface ? *surface : std::string(DEFAULT_SURFACE); }

lazycode::Result<Response, DispatchError> dispatch(const DispatchAction &action, const Params &params) {
  using Result = lazycode::Result<Response, DispatchError>;
  if (params.expectedRole != action.role) {
    return Result::err(RoleMismatchError{
        params.expectedRole, action.role,
        "Expected simulation endpoint role " + std::string(toString(params.expectedRole)) + ", received " +
            std::string(toString(action.role))});
  }
  if (std::find(params.offeredVersions.begin(), params.offeredVersions.end(), PROTOCOL_VERSION) ==
      params.offeredVersions.end()) {
    std::vector<double> offered(params.offeredVersions.begin(), params.offeredVersions.end());
    return Result::err(UnsupportedProtocolError{std::move(offered), {PROTOCOL_VERSION},
                                                "No mutually supported simulation protocol version"});
  }
  const std::set<std::string> installed(action.capabilities.begin(), action.capabilities.end());
  std::vector<Capability> missing;
  for (const Capability &capability : params.requiredCapabilities) {
    if (!installed.contains(capability)) missing.push_back(capability);
  }
  if (!missing.empty()) {
    std::string joined;
    for (size_t index = 0; index < missing.size(); index++) {
      if (index > 0) joined += ", ";
      joined += missing[index];
    }
    return Result::err(
        MissingCapabilityError{missing, "Simulation endpoint is missing required capabilities: " + joined});
  }
  Response response;
  response.protocolVersion = PROTOCOL_VERSION;
  response.role = action.role;
  response.server = action.server;
  response.capabilities.assign(installed.begin(), installed.end());
  response.surface = action.surface;
  return Result::ok(std::move(response));
}

}  // namespace handshake

}  // namespace lazycode::protocol::simulation

namespace lazycode::schema {

using lazycode::protocol::simulation::handshake::EndpointRole;
using lazycode::protocol::simulation::handshake::Params;
using lazycode::protocol::simulation::handshake::Response;
using lazycode::protocol::simulation::json_rpc::ErrorObject;
using lazycode::protocol::simulation::json_rpc::FailureResponse;
using lazycode::protocol::simulation::json_rpc::Request;
using lazycode::protocol::simulation::json_rpc::SuccessResponse;

Request Codec<Request>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string version = fields.required<std::string>("jsonrpc");
  if (version != "2.0") fields.fail("jsonrpc", "expected 2.0");
  Request out;
  if (fields.has("id")) {
    const Json id = fields.value()["id"];
    if (!lazycode::protocol::simulation::json_rpc::isValidId(id)) fields.fail("id", "expected a string, number or null");
    out.id = id;
  }
  out.method = fields.required<std::string>("method");
  if (fields.has("params")) out.params = fields.value()["params"];
  return out;
}

Json Codec<Request>::encode(const Request &value) {
  Json out = Json::object();
  out["jsonrpc"] = "2.0";
  if (value.id) out["id"] = *value.id;
  out["method"] = value.method;
  if (value.params) out["params"] = *value.params;
  return out;
}

lazycode::protocol::simulation::json_rpc::Response Codec<lazycode::protocol::simulation::json_rpc::Response>::decode(
    const Json &value) {
  using lazycode::protocol::simulation::json_rpc::Response;
  ObjectDecoder fields(value);
  const std::string version = fields.required<std::string>("jsonrpc");
  if (version != "2.0") fields.fail("jsonrpc", "expected 2.0");
  const Json id = fields.value()["id"];
  if (!lazycode::protocol::simulation::json_rpc::isValidId(id)) fields.fail("id", "expected a string, number or null");
  if (fields.has("error")) {
    ObjectDecoder errorFields(fields.value()["error"], "error");
    ErrorObject error;
    error.code = errorFields.required<double>("code");
    error.message = errorFields.required<std::string>("message");
    if (errorFields.has("data")) error.data = errorFields.value()["data"];
    return Response{FailureResponse{id, std::move(error)}};
  }
  if (!fields.has("result")) fields.fail("result", "missing required property");
  return Response{SuccessResponse{id, fields.value()["result"]}};
}

Json Codec<lazycode::protocol::simulation::json_rpc::Response>::encode(
    const lazycode::protocol::simulation::json_rpc::Response &value) {
  return std::visit(
      [](const auto &item) -> Json {
        using T = std::decay_t<decltype(item)>;
        Json out = Json{{"jsonrpc", "2.0"}, {"id", item.id}};
        if constexpr (std::is_same_v<T, SuccessResponse>) {
          out["result"] = item.result;
        } else {
          Json error = Json{{"code", item.error.code}, {"message", item.error.message}};
          if (item.error.data) error["data"] = *item.error.data;
          out["error"] = std::move(error);
        }
        return out;
      },
      value);
}

Params Codec<Params>::decode(const Json &value) {
  ObjectDecoder fields(value);
  Params out;
  if (!fields.has("client")) fields.fail("client", "missing required property");
  {
    ObjectDecoder client(fields.value()["client"], "client");
    out.client.name = client.required<std::string>("name");
    if (out.client.name.empty()) client.fail("name", "expected a non-empty string");
    out.client.version = client.required<std::string>("version");
    if (out.client.version.empty()) client.fail("version", "expected a non-empty string");
  }
  const std::string role = fields.required<std::string>("expectedRole");
  const auto parsedRole = lazycode::protocol::simulation::handshake::roleFromString(role);
  if (!parsedRole) fields.fail("expectedRole", "expected ui or backend");
  out.expectedRole = *parsedRole;
  out.offeredVersions = fields.required<std::vector<int>>("offeredVersions");
  if (out.offeredVersions.empty()) fields.fail("offeredVersions", "expected at least one version");
  for (const int version : out.offeredVersions) {
    if (version <= 0) fields.fail("offeredVersions", "expected versions greater than 0");
  }
  if (std::set<int>(out.offeredVersions.begin(), out.offeredVersions.end()).size() != out.offeredVersions.size()) {
    fields.fail("offeredVersions", "expected unique versions");
  }
  const auto uniqueCapabilities = [&fields](const char *key) {
    std::vector<std::string> capabilities = fields.required<std::vector<std::string>>(key);
    for (const std::string &capability : capabilities) {
      if (capability.empty()) fields.fail(key, "expected non-empty capabilities");
    }
    if (std::set<std::string>(capabilities.begin(), capabilities.end()).size() != capabilities.size()) {
      fields.fail(key, "expected unique capabilities");
    }
    return capabilities;
  };
  out.requiredCapabilities = uniqueCapabilities("requiredCapabilities");
  out.optionalCapabilities = uniqueCapabilities("optionalCapabilities");
  return out;
}

Json Codec<Params>::encode(const Params &value) {
  Json out = Json::object();
  out["client"] = Json{{"name", value.client.name}, {"version", value.client.version}};
  out["expectedRole"] = std::string(lazycode::protocol::simulation::handshake::toString(value.expectedRole));
  out["offeredVersions"] = value.offeredVersions;
  out["requiredCapabilities"] = value.requiredCapabilities;
  out["optionalCapabilities"] = value.optionalCapabilities;
  return out;
}

Response Codec<Response>::decode(const Json &value) {
  ObjectDecoder fields(value);
  Response out;
  out.protocolVersion = fields.required<int>("protocolVersion");
  const std::string role = fields.required<std::string>("role");
  const auto parsedRole = lazycode::protocol::simulation::handshake::roleFromString(role);
  if (!parsedRole) fields.fail("role", "expected ui or backend");
  out.role = *parsedRole;
  if (!fields.has("server")) fields.fail("server", "missing required property");
  ObjectDecoder server(fields.value()["server"], "server");
  out.server.name = server.required<std::string>("name");
  out.server.version = server.required<std::string>("version");
  out.capabilities = fields.required<std::vector<std::string>>("capabilities");
  if (std::set<std::string>(out.capabilities.begin(), out.capabilities.end()).size() != out.capabilities.size()) {
    fields.fail("capabilities", "expected unique capabilities");
  }
  out.surface = fields.optional<std::string>("surface");
  if (out.surface && out.surface->empty()) fields.fail("surface", "expected a non-empty string");
  return out;
}

Json Codec<Response>::encode(const Response &value) {
  Json out = Json::object();
  out["protocolVersion"] = value.protocolVersion;
  out["role"] = std::string(lazycode::protocol::simulation::handshake::toString(value.role));
  out["server"] = Json{{"name", value.server.name}, {"version", value.server.version}};
  out["capabilities"] = value.capabilities;
  if (value.surface) out["surface"] = *value.surface;
  return out;
}

}  // namespace lazycode::schema

namespace lazycode::protocol::simulation {

namespace frontend {

const std::vector<Capability> &capabilities() {
  static const std::vector<Capability> value = {
      "ui.type",    "ui.press",    "ui.enter",   "ui.arrow",  "ui.focus", "ui.click",
      "ui.click.semantic",        "ui.mouse",   "ui.resize", "ui.matches", "ui.state", "ui.snapshot",
  };
  return value;
}

std::optional<std::string> validateSemanticNodes(const std::vector<SemanticNode> &nodes) {
  std::set<std::string> ids;
  std::set<double> elements;
  for (const SemanticNode &node : nodes) {
    ids.insert(node.id);
    elements.insert(node.element);
  }
  if (ids.size() != nodes.size()) return "semantic node ids must be unique";
  if (elements.size() != nodes.size()) return "semantic node elements must be unique";
  for (const SemanticNode &node : nodes) {
    if (node.parent && !ids.contains(*node.parent)) return "semantic node parents must reference another node";
  }
  std::map<std::string, std::optional<std::string>> parents;
  for (const SemanticNode &node : nodes) parents[node.id] = node.parent;
  for (const SemanticNode &node : nodes) {
    std::set<std::string> visited;
    std::optional<std::string> current = node.id;
    while (current) {
      if (!visited.insert(*current).second) return "semantic node hierarchy must be acyclic";
      current = parents.at(*current);
    }
  }
  return std::nullopt;
}

PressParams pressParams(const std::string &key, const std::optional<KeyModifiers> &modifiers) {
  PressParams out;
  out.key = key;
  out.modifiers = modifiers;
  return out;
}

Request decodeRequest(const Json &value) {
  lazycode::schema::ObjectDecoder fields(value);
  const std::string version = fields.required<std::string>("jsonrpc");
  if (version != "2.0") fields.fail("jsonrpc", "expected 2.0");
  Request out;
  if (fields.has("id")) {
    const Json id = fields.value()["id"];
    if (!json_rpc::isValidId(id)) fields.fail("id", "expected a string, number or null");
    out.id = id;
  }
  out.method = fields.required<std::string>("method");
  const auto validate = [&fields]<class T>() -> Json {
    if (!fields.has("params")) fields.fail("params", "missing required property");
    return lazycode::schema::encodeValue(lazycode::schema::decodeValue<T>(fields.value()["params"]));
  };
  if (out.method == "simulation.handshake") out.params = validate.template operator()<handshake::Params>();
  else if (out.method == "ui.type") out.params = validate.template operator()<TypeParams>();
  else if (out.method == "ui.press") out.params = validate.template operator()<PressParams>();
  else if (out.method == "ui.arrow") out.params = validate.template operator()<ArrowParams>();
  else if (out.method == "ui.focus") out.params = validate.template operator()<FocusParams>();
  else if (out.method == "ui.click") out.params = validate.template operator()<ClickParams>();
  else if (out.method == "ui.mouse") out.params = validate.template operator()<MouseParams>();
  else if (out.method == "ui.resize") out.params = validate.template operator()<ResizeParams>();
  else if (out.method == "ui.matches") out.params = validate.template operator()<MatchesParams>();
  else if (out.method != "ui.enter" && out.method != "ui.state" && out.method != "ui.snapshot")
    fields.fail("method", "unknown ui method");
  return out;
}

}  // namespace frontend

}  // namespace lazycode::protocol::simulation

namespace lazycode::schema {

using namespace lazycode::protocol::simulation::frontend;

KeyModifiers Codec<KeyModifiers>::decode(const Json &value) {
  ObjectDecoder fields(value);
  KeyModifiers out;
  out.ctrl = fields.optional<bool>("ctrl");
  out.shift = fields.optional<bool>("shift");
  out.meta = fields.optional<bool>("meta");
  out.super = fields.optional<bool>("super");
  out.hyper = fields.optional<bool>("hyper");
  return out;
}

Json Codec<KeyModifiers>::encode(const KeyModifiers &value) {
  Json out = Json::object();
  put(out, "ctrl", value.ctrl);
  put(out, "shift", value.shift);
  put(out, "meta", value.meta);
  put(out, "super", value.super);
  put(out, "hyper", value.hyper);
  return out;
}

SemanticClickTarget Codec<SemanticClickTarget>::decode(const Json &value) {
  ObjectDecoder fields(value);
  SemanticClickTarget out;
  out.id = fields.required<std::string>("id");
  if (out.id.empty()) fields.fail("id", "expected a non-empty string");
  out.instance = fields.optional<std::string>("instance");
  if (out.instance && out.instance->empty()) fields.fail("instance", "expected a non-empty string");
  out.element = fields.required<double>("element");
  if (out.element < 1 || out.element != static_cast<double>(static_cast<int>(out.element)))
    fields.fail("element", "expected a positive integer");
  return out;
}

Json Codec<SemanticClickTarget>::encode(const SemanticClickTarget &value) {
  Json out = Json::object();
  out["id"] = value.id;
  put(out, "instance", value.instance);
  out["element"] = value.element;
  return out;
}

MouseModifiers Codec<MouseModifiers>::decode(const Json &value) {
  ObjectDecoder fields(value);
  MouseModifiers out;
  out.shift = fields.optional<bool>("shift");
  out.alt = fields.optional<bool>("alt");
  out.ctrl = fields.optional<bool>("ctrl");
  return out;
}

Json Codec<MouseModifiers>::encode(const MouseModifiers &value) {
  Json out = Json::object();
  put(out, "shift", value.shift);
  put(out, "alt", value.alt);
  put(out, "ctrl", value.ctrl);
  return out;
}

MouseParams Codec<MouseParams>::decode(const Json &value) {
  ObjectDecoder fields(value);
  MouseParams out;
  out.action = fields.required<std::string>("action");
  out.x = fields.required<double>("x");
  out.y = fields.required<double>("y");
  const auto whole = [](double number) { return number >= 0 && number == static_cast<double>(static_cast<int64_t>(number)); };
  if (!whole(out.x)) fields.fail("x", "expected a non-negative integer");
  if (!whole(out.y)) fields.fail("y", "expected a non-negative integer");
  if (fields.has("modifiers")) out.modifiers = fields.required<MouseModifiers>("modifiers");
  if (out.action == "move") return out;
  if (out.action == "down" || out.action == "up") {
    out.button = fields.optional<std::string>("button");
    if (out.button && *out.button != "left" && *out.button != "middle" && *out.button != "right")
      fields.fail("button", "expected left, middle or right");
    return out;
  }
  if (out.action == "scroll") {
    out.direction = fields.required<std::string>("direction");
    if (*out.direction != "up" && *out.direction != "down" && *out.direction != "left" && *out.direction != "right")
      fields.fail("direction", "expected up, down, left or right");
    return out;
  }
  fields.fail("action", "expected move, down, up or scroll");
}

Json Codec<MouseParams>::encode(const MouseParams &value) {
  Json out = Json::object();
  out["action"] = value.action;
  out["x"] = value.x;
  out["y"] = value.y;
  if (value.modifiers) out["modifiers"] = encodeValue(*value.modifiers);
  if (value.button) out["button"] = *value.button;
  if (value.direction) out["direction"] = *value.direction;
  return out;
}

Action Codec<Action>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "ui.type") return TypeAction{fields.required<std::string>("text")};
  if (type == "ui.press") return PressAction{fields.required<std::string>("key"), fields.optional<KeyModifiers>("modifiers")};
  if (type == "ui.enter") return EnterAction{};
  if (type == "ui.arrow") {
    const std::string direction = fields.required<std::string>("direction");
    if (direction != "up" && direction != "down" && direction != "left" && direction != "right")
      fields.fail("direction", "expected up, down, left or right");
    return ArrowAction{direction};
  }
  if (type == "ui.focus") return FocusAction{fields.required<double>("target")};
  if (type == "ui.mouse") return MouseAction{fields.required<MouseParams>("params")};
  if (type == "ui.click") {
    ClickAction out;
    out.target = fields.required<double>("target");
    out.x = fields.required<double>("x");
    out.y = fields.required<double>("y");
    if (fields.has("semantic")) out.semantic = fields.required<SemanticClickTarget>("semantic");
    return out;
  }
  if (type == "ui.resize") return ResizeAction{fields.required<double>("cols"), fields.required<double>("rows")};
  fields.fail("type", "unknown ui action");
}

Json Codec<Action>::encode(const Action &value) {
  return std::visit(
      [](const auto &item) -> Json {
        using T = std::decay_t<decltype(item)>;
        Json out = Json::object();
        if constexpr (std::is_same_v<T, TypeAction>) {
          out["type"] = "ui.type";
          out["text"] = item.text;
        } else if constexpr (std::is_same_v<T, PressAction>) {
          out["type"] = "ui.press";
          out["key"] = item.key;
          if (item.modifiers) out["modifiers"] = encodeValue(*item.modifiers);
        } else if constexpr (std::is_same_v<T, EnterAction>) {
          out["type"] = "ui.enter";
        } else if constexpr (std::is_same_v<T, ArrowAction>) {
          out["type"] = "ui.arrow";
          out["direction"] = item.direction;
        } else if constexpr (std::is_same_v<T, FocusAction>) {
          out["type"] = "ui.focus";
          out["target"] = item.target;
        } else if constexpr (std::is_same_v<T, MouseAction>) {
          out["type"] = "ui.mouse";
          out["params"] = encodeValue(item.params);
        } else if constexpr (std::is_same_v<T, ClickAction>) {
          out["type"] = "ui.click";
          out["target"] = item.target;
          out["x"] = item.x;
          out["y"] = item.y;
          if (item.semantic) out["semantic"] = encodeValue(*item.semantic);
        } else {
          out["type"] = "ui.resize";
          out["cols"] = item.cols;
          out["rows"] = item.rows;
        }
        return out;
      },
      value);
}

Element Codec<Element>::decode(const Json &value) {
  ObjectDecoder fields(value);
  Element out;
  out.id = fields.required<std::string>("id");
  out.num = fields.required<double>("num");
  out.x = fields.required<double>("x");
  out.y = fields.required<double>("y");
  out.width = fields.required<double>("width");
  out.height = fields.required<double>("height");
  out.focusable = fields.required<bool>("focusable");
  out.focused = fields.required<bool>("focused");
  out.clickable = fields.required<bool>("clickable");
  out.editor = fields.required<bool>("editor");
  return out;
}

Json Codec<Element>::encode(const Element &value) {
  return Json{{"id", value.id},       {"num", value.num},     {"x", value.x},
              {"y", value.y},        {"width", value.width}, {"height", value.height},
              {"focusable", value.focusable}, {"focused", value.focused}, {"clickable", value.clickable},
              {"editor", value.editor}};
}

State Codec<State>::decode(const Json &value) {
  ObjectDecoder fields(value);
  State out;
  if (!fields.has("focused")) fields.fail("focused", "missing required property");
  ObjectDecoder focused(fields.value()["focused"], "focused");
  out.focused.renderable = focused.optional<double>("renderable");
  out.focused.editor = focused.required<bool>("editor");
  out.elements = fields.required<std::vector<Element>>("elements");
  return out;
}

Json Codec<State>::encode(const State &value) {
  Json focused = Json::object();
  put(focused, "renderable", value.focused.renderable);
  focused["editor"] = value.focused.editor;
  Json elements = Json::array();
  for (const Element &element : value.elements) elements.push_back(encodeValue(element));
  return Json{{"focused", std::move(focused)}, {"elements", std::move(elements)}};
}

SemanticNode Codec<SemanticNode>::decode(const Json &value) {
  ObjectDecoder fields(value);
  SemanticNode out;
  out.id = fields.required<std::string>("id");
  if (out.id.empty()) fields.fail("id", "expected a non-empty string");
  out.instance = fields.optional<std::string>("instance");
  if (out.instance && out.instance->empty()) fields.fail("instance", "expected a non-empty string");
  out.parent = fields.optional<std::string>("parent");
  if (out.parent && out.parent->empty()) fields.fail("parent", "expected a non-empty string");
  out.role = fields.required<std::string>("role");
  if (out.role.empty()) fields.fail("role", "expected a non-empty string");
  out.label = fields.optional<std::string>("label");
  if (out.label && out.label->empty()) fields.fail("label", "expected a non-empty string");
  out.element = fields.required<double>("element");
  if (out.element < 1 || out.element != static_cast<double>(static_cast<int>(out.element)))
    fields.fail("element", "expected a positive integer");
  out.focused = fields.optional<bool>("focused");
  out.selected = fields.optional<bool>("selected");
  out.expanded = fields.optional<bool>("expanded");
  out.disabled = fields.optional<bool>("disabled");
  return out;
}

Json Codec<SemanticNode>::encode(const SemanticNode &value) {
  Json out = Json::object();
  out["id"] = value.id;
  put(out, "instance", value.instance);
  put(out, "parent", value.parent);
  out["role"] = value.role;
  put(out, "label", value.label);
  out["element"] = value.element;
  put(out, "focused", value.focused);
  put(out, "selected", value.selected);
  put(out, "expanded", value.expanded);
  put(out, "disabled", value.disabled);
  return out;
}

SemanticSnapshot Codec<SemanticSnapshot>::decode(const Json &value) {
  ObjectDecoder fields(value);
  SemanticSnapshot out;
  out.format = fields.required<std::string>("format");
  if (out.format != "opencode-ui-snapshot-v1") fields.fail("format", "expected opencode-ui-snapshot-v1");
  out.nodes = fields.required<std::vector<SemanticNode>>("nodes");
  if (const auto problem = lazycode::protocol::simulation::frontend::validateSemanticNodes(out.nodes)) {
    fields.fail("nodes", *problem);
  }
  return out;
}

Json Codec<SemanticSnapshot>::encode(const SemanticSnapshot &value) {
  Json nodes = Json::array();
  for (const SemanticNode &node : value.nodes) nodes.push_back(encodeValue(node));
  return Json{{"format", value.format}, {"nodes", std::move(nodes)}};
}

MatchesParams Codec<MatchesParams>::decode(const Json &value) {
  ObjectDecoder fields(value);
  return MatchesParams{fields.required<std::string>("text")};
}

Json Codec<MatchesParams>::encode(const MatchesParams &value) { return Json{{"text", value.text}}; }

TypeParams Codec<TypeParams>::decode(const Json &value) {
  ObjectDecoder fields(value);
  return TypeParams{fields.required<std::string>("text")};
}

Json Codec<TypeParams>::encode(const TypeParams &value) { return Json{{"text", value.text}}; }

PressParams Codec<PressParams>::decode(const Json &value) {
  ObjectDecoder fields(value);
  PressParams out;
  out.key = fields.required<std::string>("key");
  out.modifiers = fields.optional<KeyModifiers>("modifiers");
  return out;
}

Json Codec<PressParams>::encode(const PressParams &value) {
  Json out = Json::object();
  out["key"] = value.key;
  if (value.modifiers) out["modifiers"] = encodeValue(*value.modifiers);
  return out;
}

ArrowParams Codec<ArrowParams>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string direction = fields.required<std::string>("direction");
  if (direction != "up" && direction != "down" && direction != "left" && direction != "right")
    fields.fail("direction", "expected up, down, left or right");
  return ArrowParams{direction};
}

Json Codec<ArrowParams>::encode(const ArrowParams &value) { return Json{{"direction", value.direction}}; }

FocusParams Codec<FocusParams>::decode(const Json &value) {
  ObjectDecoder fields(value);
  return FocusParams{fields.required<double>("target")};
}

Json Codec<FocusParams>::encode(const FocusParams &value) { return Json{{"target", value.target}}; }

ClickParams Codec<ClickParams>::decode(const Json &value) {
  ObjectDecoder fields(value);
  ClickParams out;
  out.target = fields.required<double>("target");
  out.x = fields.required<double>("x");
  out.y = fields.required<double>("y");
  if (fields.has("semantic")) out.semantic = fields.required<SemanticClickTarget>("semantic");
  return out;
}

Json Codec<ClickParams>::encode(const ClickParams &value) {
  Json out = Json::object();
  out["target"] = value.target;
  out["x"] = value.x;
  out["y"] = value.y;
  if (value.semantic) out["semantic"] = encodeValue(*value.semantic);
  return out;
}

ResizeParams Codec<ResizeParams>::decode(const Json &value) {
  ObjectDecoder fields(value);
  return ResizeParams{fields.required<double>("cols"), fields.required<double>("rows")};
}

Json Codec<ResizeParams>::encode(const ResizeParams &value) {
  return Json{{"cols", value.cols}, {"rows", value.rows}};
}

}  // namespace lazycode::schema
