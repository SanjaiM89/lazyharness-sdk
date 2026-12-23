#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "protocol/api.hpp"
#include "util/result.hpp"

namespace lazycode::protocol::simulation {

using Json = lazycode::schema::Json;

// JSON-RPC 2.0 envelope shared by every simulation message. The id is a
// string, a number or null; it stays JSON so unknown shapes survive.
using Id = Json;

namespace json_rpc {

inline constexpr std::string_view VERSION = "2.0";

bool isValidId(const Json &value);

struct ErrorObject {
  double code = 0;
  std::string message;
  std::optional<Json> data;

  bool operator==(const ErrorObject &) const = default;
};

struct Request {
  std::optional<Id> id;
  std::string method;
  std::optional<Json> params;

  bool operator==(const Request &) const = default;
};

struct SuccessResponse {
  Id id;
  Json result;

  bool operator==(const SuccessResponse &) const = default;
};

struct FailureResponse {
  Id id;
  ErrorObject error;

  bool operator==(const FailureResponse &) const = default;
};

using Response = std::variant<SuccessResponse, FailureResponse>;

// A response for a request that expects one; nullopt when the request had no
// id, like JSON-RPC notifications.
std::optional<Response> success(const std::optional<Id> &id, const Json &result);

// A failure response; a missing id becomes null.
FailureResponse failure(const std::optional<Id> &id, const std::string &message);

}  // namespace json_rpc

namespace handshake {

inline constexpr int PROTOCOL_VERSION = 1;
inline constexpr std::string_view DEFAULT_SURFACE = "terminal";

using Capability = std::string;

enum class EndpointRole { ui, backend };
std::string_view toString(EndpointRole role);
std::optional<EndpointRole> roleFromString(std::string_view value);

// The surface a handshake response declares; absent means the default.
std::string surfaceOf(const std::optional<std::string> &surface);

struct Identity {
  std::string name;
  std::string version;

  bool operator==(const Identity &) const = default;
};

struct Params {
  Identity client;
  EndpointRole expectedRole = EndpointRole::ui;
  std::vector<int> offeredVersions;
  std::vector<Capability> requiredCapabilities;
  std::vector<Capability> optionalCapabilities;

  bool operator==(const Params &) const = default;
};

struct Response {
  int protocolVersion = PROTOCOL_VERSION;
  EndpointRole role = EndpointRole::ui;
  Identity server;
  std::vector<Capability> capabilities;
  std::optional<std::string> surface;

  bool operator==(const Response &) const = default;
};

// What the endpoint can do, as the handshake compares it to a request.
struct DispatchAction {
  EndpointRole role = EndpointRole::ui;
  Identity server;
  std::vector<Capability> capabilities;
  std::optional<std::string> surface;
};

struct RoleMismatchError {
  EndpointRole expected = EndpointRole::ui;
  EndpointRole actual = EndpointRole::ui;
  std::string message;

  bool operator==(const RoleMismatchError &) const = default;
};

struct UnsupportedProtocolError {
  std::vector<double> offered;
  std::vector<int> supported;
  std::string message;

  bool operator==(const UnsupportedProtocolError &) const = default;
};

struct MissingCapabilityError {
  std::vector<Capability> missing;
  std::string message;

  bool operator==(const MissingCapabilityError &) const = default;
};

using DispatchError = std::variant<RoleMismatchError, UnsupportedProtocolError, MissingCapabilityError>;

// Answer a handshake request, or report why it cannot be served.
lazycode::Result<Response, DispatchError> dispatch(const DispatchAction &action, const Params &params);

}  // namespace handshake

// The core frontend protocol: methods that mean the same on every surface.
// Coordinates and sizes are in the surface's units: cells for a terminal,
// logical points for an image.
namespace frontend {

using Capability = handshake::Capability;

const std::vector<Capability> &capabilities();

struct KeyModifiers {
  std::optional<bool> ctrl;
  std::optional<bool> shift;
  std::optional<bool> meta;
  std::optional<bool> super;
  std::optional<bool> hyper;

  bool operator==(const KeyModifiers &) const = default;
};

struct SemanticClickTarget {
  std::string id;
  std::optional<std::string> instance;
  double element = 0;

  bool operator==(const SemanticClickTarget &) const = default;
};

struct MouseModifiers {
  std::optional<bool> shift;
  std::optional<bool> alt;
  std::optional<bool> ctrl;

  bool operator==(const MouseModifiers &) const = default;
};

// One mouse action: move, down/up (with a button), or scroll (with a
// direction). x and y are non-negative integers.
struct MouseParams {
  std::string action;  // "move" | "down" | "up" | "scroll"
  double x = 0;
  double y = 0;
  std::optional<MouseModifiers> modifiers;
  std::optional<std::string> button;     // left | middle | right
  std::optional<std::string> direction;  // up | down | left | right

  bool operator==(const MouseParams &) const = default;
};

struct TypeAction {
  std::string text;
  bool operator==(const TypeAction &) const = default;
};
struct PressAction {
  std::string key;
  std::optional<KeyModifiers> modifiers;
  bool operator==(const PressAction &) const = default;
};
struct EnterAction {
  bool operator==(const EnterAction &) const = default;
};
struct ArrowAction {
  std::string direction;  // up | down | left | right
  bool operator==(const ArrowAction &) const = default;
};
struct FocusAction {
  double target = 0;
  bool operator==(const FocusAction &) const = default;
};
struct MouseAction {
  MouseParams params;
  bool operator==(const MouseAction &) const = default;
};
struct ClickAction {
  double target = 0;
  double x = 0;
  double y = 0;
  std::optional<SemanticClickTarget> semantic;
  bool operator==(const ClickAction &) const = default;
};
struct ResizeAction {
  double cols = 0;
  double rows = 0;
  bool operator==(const ResizeAction &) const = default;
};

// The `ui.*` actions, tagged by `type` on the wire.
using Action = std::variant<TypeAction, PressAction, EnterAction, ArrowAction, FocusAction, MouseAction,
                            ClickAction, ResizeAction>;

struct Element {
  std::string id;
  double num = 0;
  double x = 0;
  double y = 0;
  double width = 0;
  double height = 0;
  bool focusable = false;
  bool focused = false;
  bool clickable = false;
  bool editor = false;

  bool operator==(const Element &) const = default;
};

struct State {
  struct Focused {
    std::optional<double> renderable;
    bool editor = false;

    bool operator==(const Focused &) const = default;
  };

  Focused focused;
  std::vector<Element> elements;

  bool operator==(const State &) const = default;
};

struct SemanticNode {
  std::string id;
  std::optional<std::string> instance;
  std::optional<std::string> parent;
  std::string role;
  std::optional<std::string> label;
  double element = 0;
  std::optional<bool> focused;
  std::optional<bool> selected;
  std::optional<bool> expanded;
  std::optional<bool> disabled;

  bool operator==(const SemanticNode &) const = default;
};

// Why a node list is not a valid snapshot, or nullopt when it is: ids and
// elements unique, parents present, hierarchy acyclic.
std::optional<std::string> validateSemanticNodes(const std::vector<SemanticNode> &nodes);

struct SemanticSnapshot {
  std::string format = "opencode-ui-snapshot-v1";
  std::vector<SemanticNode> nodes;

  bool operator==(const SemanticSnapshot &) const = default;
};

struct MatchesParams {
  std::string text;
  bool operator==(const MatchesParams &) const = default;
};

struct TypeParams {
  std::string text;
  bool operator==(const TypeParams &) const = default;
};

struct PressParams {
  std::string key;
  std::optional<KeyModifiers> modifiers;
  bool operator==(const PressParams &) const = default;
};

PressParams pressParams(const std::string &key, const std::optional<KeyModifiers> &modifiers = std::nullopt);

struct ArrowParams {
  std::string direction;
  bool operator==(const ArrowParams &) const = default;
};

struct FocusParams {
  double target = 0;
  bool operator==(const FocusParams &) const = default;
};

struct ClickParams {
  double target = 0;
  double x = 0;
  double y = 0;
  std::optional<SemanticClickTarget> semantic;
  bool operator==(const ClickParams &) const = default;
};

struct ResizeParams {
  double cols = 0;
  double rows = 0;
  bool operator==(const ResizeParams &) const = default;
};

// A decoded frontend request: the method and its validated params.
struct Request {
  std::optional<Id> id;
  std::string method;
  std::optional<Json> params;

  bool operator==(const Request &) const = default;
};

// Decode a frontend request, validating the method and its params. Throws
// DecodeFailure on anything the protocol does not define.
Request decodeRequest(const Json &value);

}  // namespace frontend

}  // namespace lazycode::protocol::simulation

namespace lazycode::schema {

template <>
struct Codec<lazycode::protocol::simulation::json_rpc::Request> {
  static lazycode::protocol::simulation::json_rpc::Request decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::json_rpc::Request &value);
};

template <>
struct Codec<lazycode::protocol::simulation::json_rpc::Response> {
  static lazycode::protocol::simulation::json_rpc::Response decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::json_rpc::Response &value);
};

template <>
struct Codec<lazycode::protocol::simulation::handshake::Params> {
  static lazycode::protocol::simulation::handshake::Params decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::handshake::Params &value);
};

template <>
struct Codec<lazycode::protocol::simulation::handshake::Response> {
  static lazycode::protocol::simulation::handshake::Response decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::handshake::Response &value);
};


template <>
struct Codec<lazycode::protocol::simulation::frontend::KeyModifiers> {
  static lazycode::protocol::simulation::frontend::KeyModifiers decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::frontend::KeyModifiers &value);
};

template <>
struct Codec<lazycode::protocol::simulation::frontend::SemanticClickTarget> {
  static lazycode::protocol::simulation::frontend::SemanticClickTarget decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::frontend::SemanticClickTarget &value);
};

template <>
struct Codec<lazycode::protocol::simulation::frontend::MouseModifiers> {
  static lazycode::protocol::simulation::frontend::MouseModifiers decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::frontend::MouseModifiers &value);
};

template <>
struct Codec<lazycode::protocol::simulation::frontend::MouseParams> {
  static lazycode::protocol::simulation::frontend::MouseParams decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::frontend::MouseParams &value);
};

template <>
struct Codec<lazycode::protocol::simulation::frontend::Action> {
  static lazycode::protocol::simulation::frontend::Action decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::frontend::Action &value);
};

template <>
struct Codec<lazycode::protocol::simulation::frontend::Element> {
  static lazycode::protocol::simulation::frontend::Element decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::frontend::Element &value);
};

template <>
struct Codec<lazycode::protocol::simulation::frontend::State> {
  static lazycode::protocol::simulation::frontend::State decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::frontend::State &value);
};

template <>
struct Codec<lazycode::protocol::simulation::frontend::SemanticNode> {
  static lazycode::protocol::simulation::frontend::SemanticNode decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::frontend::SemanticNode &value);
};

template <>
struct Codec<lazycode::protocol::simulation::frontend::SemanticSnapshot> {
  static lazycode::protocol::simulation::frontend::SemanticSnapshot decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::frontend::SemanticSnapshot &value);
};

template <>
struct Codec<lazycode::protocol::simulation::frontend::MatchesParams> {
  static lazycode::protocol::simulation::frontend::MatchesParams decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::frontend::MatchesParams &value);
};

template <>
struct Codec<lazycode::protocol::simulation::frontend::TypeParams> {
  static lazycode::protocol::simulation::frontend::TypeParams decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::frontend::TypeParams &value);
};

template <>
struct Codec<lazycode::protocol::simulation::frontend::PressParams> {
  static lazycode::protocol::simulation::frontend::PressParams decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::frontend::PressParams &value);
};

template <>
struct Codec<lazycode::protocol::simulation::frontend::ArrowParams> {
  static lazycode::protocol::simulation::frontend::ArrowParams decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::frontend::ArrowParams &value);
};

template <>
struct Codec<lazycode::protocol::simulation::frontend::FocusParams> {
  static lazycode::protocol::simulation::frontend::FocusParams decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::frontend::FocusParams &value);
};

template <>
struct Codec<lazycode::protocol::simulation::frontend::ClickParams> {
  static lazycode::protocol::simulation::frontend::ClickParams decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::frontend::ClickParams &value);
};

template <>
struct Codec<lazycode::protocol::simulation::frontend::ResizeParams> {
  static lazycode::protocol::simulation::frontend::ResizeParams decode(const Json &value);
  static Json encode(const lazycode::protocol::simulation::frontend::ResizeParams &value);
};

}  // namespace lazycode::schema
