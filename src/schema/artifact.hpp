#pragma once

#include <array>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"
#include "schema/session_id.hpp"

namespace lazycode::schema::artifact {

// An "art_" prefixed artifact identifier.
using ID = std::string;

bool isValidID(std::string_view value);
ID createID();

// Trimmed and non-empty.
using ProviderID = std::string;
std::optional<ProviderID> decodeProviderID(std::string_view value);

enum class Capability { static_, spa, serverCode, sqlite, kv, blob, cron, durableObjects };
std::string_view toString(Capability value);
std::optional<Capability> capabilityFromString(std::string_view value);

// Who can open an artifact: people who reach this server, the provider's
// signed-in members, or anyone.
enum class Visibility { local, private_, public_ };
std::string_view toString(Visibility value);
std::optional<Visibility> visibilityFromString(std::string_view value);

struct Provider {
  ProviderID id;
  std::string name;
  std::vector<Capability> capabilities;
  std::vector<Visibility> audiences;
  Visibility defaultAudience = Visibility::private_;
  bool default_ = false;

  bool operator==(const Provider &) const = default;
};

enum class BindingKind { sqlite, kv, blob };
std::string_view toString(BindingKind value);
std::optional<BindingKind> bindingKindFromString(std::string_view value);

struct Binding {
  std::string name;
  BindingKind kind = BindingKind::sqlite;
  // Folders of SQL files applied in name order before the server code deploys.
  std::optional<std::vector<std::string>> migrations;

  bool operator==(const Binding &) const = default;
};

struct Cron {
  std::string schedule;
  std::optional<std::string> path;

  bool operator==(const Cron &) const = default;
};

// What an artifact deploys, from its artifact.json. Without one, every file is
// a public static asset.
struct Manifest {
  std::optional<std::string> assets;
  bool spa = false;
  std::optional<std::string> server;
  std::vector<Binding> bindings;
  std::vector<Cron> crons;

  bool operator==(const Manifest &) const = default;
};

struct Time {
  double created = 0;
  double updated = 0;

  bool operator==(const Time &) const = default;
};

struct Info {
  ID id;
  ProviderID provider;
  std::optional<session_id::SessionID> sessionID;
  std::string title;
  std::string entry;
  std::string url;
  // Unknown for an artifact published before providers declared audiences.
  std::optional<Visibility> visibility;
  Time time;

  bool operator==(const Info &) const = default;
};

struct Content {
  Info info;
  // UTF-8 text files up to 64 KiB each and 256 KiB in all, by path.
  std::map<std::string, std::string> files;
  // The byte size of each file left out of files: binary, or past the limits.
  std::map<std::string, double> omitted;
  // live from the provider, or snapshot from the copy saved when last
  // published.
  bool live = true;

  bool operator==(const Content &) const = default;
};

struct CreateInput {
  std::string title;
  std::map<std::string, std::string> files;
  std::optional<std::string> entry;
  std::optional<ProviderID> provider;
  std::optional<Visibility> visibility;
  std::optional<session_id::SessionID> sessionID;

  bool operator==(const CreateInput &) const = default;
};

struct UpdateInput {
  std::optional<std::string> title;
  std::map<std::string, std::string> files;
  std::optional<std::string> entry;
  std::optional<session_id::SessionID> sessionID;

  bool operator==(const UpdateInput &) const = default;
};

namespace events {

const event::Definition &Updated();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::artifact

namespace lazycode::schema {

template <>
struct Codec<artifact::Capability> {
  static artifact::Capability decode(const Json &value);
  static Json encode(artifact::Capability value);
};

template <>
struct Codec<artifact::Visibility> {
  static artifact::Visibility decode(const Json &value);
  static Json encode(artifact::Visibility value);
};

template <>
struct Codec<artifact::Provider> {
  static artifact::Provider decode(const Json &value);
  static Json encode(const artifact::Provider &value);
};

template <>
struct Codec<artifact::Binding> {
  static artifact::Binding decode(const Json &value);
  static Json encode(const artifact::Binding &value);
};

template <>
struct Codec<artifact::Cron> {
  static artifact::Cron decode(const Json &value);
  static Json encode(const artifact::Cron &value);
};

template <>
struct Codec<artifact::Manifest> {
  static artifact::Manifest decode(const Json &value);
  static Json encode(const artifact::Manifest &value);
};

template <>
struct Codec<artifact::Time> {
  static artifact::Time decode(const Json &value);
  static Json encode(const artifact::Time &value);
};

template <>
struct Codec<artifact::Info> {
  static artifact::Info decode(const Json &value);
  static Json encode(const artifact::Info &value);
};

template <>
struct Codec<artifact::Content> {
  static artifact::Content decode(const Json &value);
  static Json encode(const artifact::Content &value);
};

template <>
struct Codec<artifact::CreateInput> {
  static artifact::CreateInput decode(const Json &value);
  static Json encode(const artifact::CreateInput &value);
};

template <>
struct Codec<artifact::UpdateInput> {
  static artifact::UpdateInput decode(const Json &value);
  static Json encode(const artifact::UpdateInput &value);
};

}  // namespace lazycode::schema
