#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"

namespace lazycode::schema::credential {

using ID = std::string;
ID createID();

using Metadata = std::map<std::string, Json>;

struct OAuth {
  std::string methodID;
  std::string refresh;
  std::string access;
  int64_t expires = 0;
  std::optional<Metadata> metadata;

  bool operator==(const OAuth &) const = default;
};

struct Key {
  std::string key;
  std::optional<Metadata> metadata;

  bool operator==(const Key &) const = default;
};

// References a credential source managed outside the credential store.
struct External {
  std::string methodID;
  std::optional<Metadata> metadata;

  bool operator==(const External &) const = default;
};

using Value = std::variant<OAuth, Key, External>;

struct Entry {
  ID id;
  std::string integrationID;
  std::string label;
  bool active = false;
  Value value;

  bool operator==(const Entry &) const = default;
};

struct CreateInput {
  std::optional<ID> id;
  std::string integrationID;
  std::optional<std::string> label;
  Value value;
  std::optional<bool> activate;

  bool operator==(const CreateInput &) const = default;
};

struct UpdatedData {
  std::string integrationID;
  std::string credentialID;

  bool operator==(const UpdatedData &) const = default;
};

struct SwitchedData {
  std::string integrationID;
  std::optional<std::string> credentialID;

  bool operator==(const SwitchedData &) const = default;
};

namespace events {

// A login was added, renamed or removed; every change is to exactly one
// credential.
const event::Definition &Updated();
const event::Definition &Switched();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::credential

namespace lazycode::schema {

template <>
struct Codec<credential::OAuth> {
  static credential::OAuth decode(const Json &value);
  static Json encode(const credential::OAuth &value);
};

template <>
struct Codec<credential::Key> {
  static credential::Key decode(const Json &value);
  static Json encode(const credential::Key &value);
};

template <>
struct Codec<credential::External> {
  static credential::External decode(const Json &value);
  static Json encode(const credential::External &value);
};

template <>
struct Codec<credential::Value> {
  static credential::Value decode(const Json &value);
  static Json encode(const credential::Value &value);
};

template <>
struct Codec<credential::Entry> {
  static credential::Entry decode(const Json &value);
  static Json encode(const credential::Entry &value);
};

template <>
struct Codec<credential::CreateInput> {
  static credential::CreateInput decode(const Json &value);
  static Json encode(const credential::CreateInput &value);
};

}  // namespace lazycode::schema
