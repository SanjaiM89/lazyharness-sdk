#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "schema/codec.hpp"
#include "schema/location.hpp"
#include "schema/model.hpp"
#include "schema/money.hpp"
#include "schema/permission.hpp"
#include "schema/session_asset.hpp"
#include "schema/session_event.hpp"
#include "schema/session_fork.hpp"
#include "schema/session_id.hpp"
#include "schema/session_metadata.hpp"
#include "schema/session_revert.hpp"
#include "schema/token_usage.hpp"
#include "schema/workspace_id.hpp"
#include "util/result.hpp"

namespace lazycode::schema::session {

using ID = session_id::SessionID;
using Metadata = session_metadata::SessionMetadata;
using ForkBoundary = session_fork::Boundary;

// The session event module, as upstream re-exports it.
namespace event = session_event;

enum class Outcome { succeeded, failed, interrupted };
std::string_view toString(Outcome value);

struct Fork {
  ID sessionID;
  ForkBoundary boundary;

  bool operator==(const Fork &) const = default;
};

struct Info {
  ID id;
  std::optional<ID> parentID;
  std::optional<Fork> fork;
  project_id::ProjectID projectID;
  std::optional<std::string> agent;
  std::optional<model::Ref> model;
  money::USD cost = 0;
  token_usage::Info tokens;
  // Outcome of the last completed execution, recorded at time.idle.
  std::optional<Outcome> outcome;
  struct Time {
    double created = 0;
    double updated = 0;
    std::optional<double> busy;
    std::optional<double> idle;
    std::optional<double> viewed;
    std::optional<double> archived;

    bool operator==(const Time &) const = default;
  } time;
  std::optional<std::string> title;
  location::Ref location;
  std::optional<std::string> subpath;
  std::optional<Metadata> metadata;
  std::optional<permission::Ruleset> permissions;
  std::optional<session_revert::Revert> revert;

  bool operator==(const Info &) const = default;
};

enum class Direction { previous, next };
std::string_view toString(Direction value);

struct ListAnchor {
  ID id;
  double time = 0;
  Direction direction = Direction::next;

  bool operator==(const ListAnchor &) const = default;
};

using Order = session_asset::Order;

// The query fields shared by the list filter and every cursor shape. The
// outer optional is presence in the JSON; for parentID the inner nullopt is
// the root-only filter encoded as the string "null".
struct ListFilterFields {
  std::optional<Order> order;
  std::optional<std::string> search;
  std::optional<std::optional<ID>> parentID;
  std::optional<bool> archived;

  bool operator==(const ListFilterFields &) const = default;
};

struct ListFilter {
  ListFilterFields filter;
  std::optional<std::string> directory;
  std::optional<project_id::ProjectID> project;
  std::optional<std::string> subpath;

  bool operator==(const ListFilter &) const = default;
};

struct ListCursorDirectory {
  ListFilterFields filter;
  std::string directory;
  ListAnchor anchor;

  bool operator==(const ListCursorDirectory &) const = default;
};

struct ListCursorProject {
  ListFilterFields filter;
  project_id::ProjectID project;
  std::optional<std::string> subpath;
  ListAnchor anchor;

  bool operator==(const ListCursorProject &) const = default;
};

struct ListCursorPlain {
  ListFilterFields filter;
  ListAnchor anchor;

  bool operator==(const ListCursorPlain &) const = default;
};

using ListCursorInput = std::variant<ListCursorDirectory, ListCursorProject, ListCursorPlain>;

// Opaque pagination cursor returned as cursor.previous or cursor.next.
using ListCursor = std::string;

ListCursor makeListCursor(const ListCursorInput &input);
// Fails with "Invalid cursor" for anything that is not a valid cursor.
Result<ListCursorInput, std::string> parseListCursor(std::string_view input);

}  // namespace lazycode::schema::session

namespace lazycode::schema {

template <>
struct Codec<session::Outcome> {
  static session::Outcome decode(const Json &value);
  static Json encode(session::Outcome value);
};

template <>
struct Codec<session::Direction> {
  static session::Direction decode(const Json &value);
  static Json encode(session::Direction value);
};

template <>
struct Codec<session::Info> {
  static session::Info decode(const Json &value);
  static Json encode(const session::Info &value);
};

template <>
struct Codec<session::ListAnchor> {
  static session::ListAnchor decode(const Json &value);
  static Json encode(const session::ListAnchor &value);
};

template <>
struct Codec<session::ListFilter> {
  static session::ListFilter decode(const Json &value);
  static Json encode(const session::ListFilter &value);
};

template <>
struct Codec<session::ListCursorDirectory> {
  static session::ListCursorDirectory decode(const Json &value);
  static Json encode(const session::ListCursorDirectory &value);
};

template <>
struct Codec<session::ListCursorProject> {
  static session::ListCursorProject decode(const Json &value);
  static Json encode(const session::ListCursorProject &value);
};

template <>
struct Codec<session::ListCursorPlain> {
  static session::ListCursorPlain decode(const Json &value);
  static Json encode(const session::ListCursorPlain &value);
};

}  // namespace lazycode::schema
