#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/codec.hpp"

// The machines API: other computers this server works on through their
// workers. Behind the machines flag. Experimental: may change without
// compatibility guarantees.

namespace lazycode::schema::machine {

// A machine's name, as a path will use it: `gpu:/work`. Two characters or
// more, so a Windows drive such as `C:` is never a machine, and never `local`,
// which is the server's own machine. At most 63 characters.
using Name = std::string;
bool isValidName(std::string_view value);

// A worker version: major.minor.patch in ASCII digits with no leading zeros.
using Version = std::string;
bool isValidVersion(std::string_view value);

enum class UpdateMode { drain, force };
std::string_view toString(UpdateMode value);

enum class UpdateState { downloading, draining, restarting, upToDate };
std::string_view toString(UpdateState value);

struct ProtocolMismatch {
  int64_t worker = 0;
  int64_t server = 0;

  bool operator==(const ProtocolMismatch &) const = default;
};

struct ProtocolError {
  bool operator==(const ProtocolError &) const = default;
};

using Refusal = std::variant<ProtocolMismatch, ProtocolError>;

struct WebSocketTransport {
  bool operator==(const WebSocketTransport &) const = default;
};

struct IrohTransport {
  struct Route {
    enum class Path { direct, relayed };
    Path path = Path::direct;
    // Round-trip time in milliseconds.
    double rtt = 0;

    bool operator==(const Route &) const = default;
  };
  std::optional<Route> route;

  bool operator==(const IrohTransport &) const = default;
};

using Transport = std::variant<WebSocketTransport, IrohTransport>;

struct Unpaired {
  bool operator==(const Unpaired &) const = default;
};

struct Offline {
  bool operator==(const Offline &) const = default;
};

struct Online {
  std::string os;
  std::string arch;
  // The worker's version, when it reports one.
  std::optional<std::string> version;
  std::optional<Transport> connection;

  bool operator==(const Online &) const = default;
};

// The worker's last connection was refused, and none has been served since.
struct Incompatible {
  Refusal reason;

  bool operator==(const Incompatible &) const = default;
};

using Status = std::variant<Unpaired, Offline, Online, Incompatible>;

struct Info {
  std::string id;
  Status status;

  bool operator==(const Info &) const = default;
};

// A URL the machine's worker can dial this server at.
struct Reach {
  std::string url;

  bool operator==(const Reach &) const = default;
};

// An http:// or https:// URL for an Iroh relay server.
using RelayUrl = std::string;
bool isRelayUrl(std::string_view value);

struct IrohReach {
  // Custom Iroh relay URLs to use instead of n0's public relays.
  std::optional<std::vector<RelayUrl>> relays;

  bool operator==(const IrohReach &) const = default;
};

using InviteReach = std::variant<Reach, IrohReach>;

struct AddPayload {
  std::string name;
  std::vector<Reach> reach;
  std::optional<bool> replace;

  bool operator==(const AddPayload &) const = default;
};

struct UpdatePayload {
  // The worker version to run; the version this server recommends when absent.
  std::optional<std::string> version;
  // drain when absent.
  std::optional<UpdateMode> mode;

  bool operator==(const UpdatePayload &) const = default;
};

// The worker's first answer to an update, and the work in progress a draining
// update waits for.
struct UpdateResult {
  std::string machine;
  Version version;
  UpdateState state = UpdateState::downloading;
  std::optional<int64_t> runningProcesses;
  std::optional<int64_t> activeForwards;

  bool operator==(const UpdateResult &) const = default;
};

struct Invite {
  std::string name;
  std::string join;
  int64_t expires = 0;
  std::vector<InviteReach> reach;

  bool operator==(const Invite &) const = default;
};

}  // namespace lazycode::schema::machine

namespace lazycode::schema {

template <>
struct Codec<machine::UpdateMode> {
  static machine::UpdateMode decode(const Json &value);
  static Json encode(machine::UpdateMode value);
};

template <>
struct Codec<machine::UpdateState> {
  static machine::UpdateState decode(const Json &value);
  static Json encode(machine::UpdateState value);
};

template <>
struct Codec<machine::Refusal> {
  static machine::Refusal decode(const Json &value);
  static Json encode(const machine::Refusal &value);
};

template <>
struct Codec<machine::Transport> {
  static machine::Transport decode(const Json &value);
  static Json encode(const machine::Transport &value);
};

template <>
struct Codec<machine::Status> {
  static machine::Status decode(const Json &value);
  static Json encode(const machine::Status &value);
};

template <>
struct Codec<machine::Info> {
  static machine::Info decode(const Json &value);
  static Json encode(const machine::Info &value);
};

template <>
struct Codec<machine::Reach> {
  static machine::Reach decode(const Json &value);
  static Json encode(const machine::Reach &value);
};

template <>
struct Codec<machine::InviteReach> {
  static machine::InviteReach decode(const Json &value);
  static Json encode(const machine::InviteReach &value);
};

template <>
struct Codec<machine::AddPayload> {
  static machine::AddPayload decode(const Json &value);
  static Json encode(const machine::AddPayload &value);
};

template <>
struct Codec<machine::UpdatePayload> {
  static machine::UpdatePayload decode(const Json &value);
  static Json encode(const machine::UpdatePayload &value);
};

template <>
struct Codec<machine::UpdateResult> {
  static machine::UpdateResult decode(const Json &value);
  static Json encode(const machine::UpdateResult &value);
};

template <>
struct Codec<machine::Invite> {
  static machine::Invite decode(const Json &value);
  static Json encode(const machine::Invite &value);
};

}  // namespace lazycode::schema
