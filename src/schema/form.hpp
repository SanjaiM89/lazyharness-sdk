#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"

namespace lazycode::schema::form {

using ID = std::string;
// id defaults to a fresh frm_ identifier.
ID createID(std::optional<std::string> id = std::nullopt);

using Metadata = std::map<std::string, Json>;

struct Option {
  std::string value;
  std::string label;
  std::optional<std::string> description;

  bool operator==(const Option &) const = default;
};

// One visibility condition on a field; a field's `when` is a list that must all
// hold against the current answers.
struct When {
  std::string key;
  enum class Op { eq, neq } op = Op::eq;
  std::variant<std::string, double, bool> value;

  bool operator==(const When &) const = default;
};

struct FieldBase {
  std::string key;
  std::optional<std::string> title;
  std::optional<std::string> description;
  std::optional<bool> required;
  std::optional<bool> hidden;
  std::optional<std::vector<When>> when;
};

struct StringField : FieldBase {
  std::optional<std::string> format;  // email, uri, date, date-time
  std::optional<int64_t> minLength;
  std::optional<int64_t> maxLength;
  std::optional<std::string> pattern;
  std::optional<std::string> placeholder;
  std::optional<std::string> defaultValue;
  std::optional<std::vector<Option>> options;
  std::optional<bool> custom;

  bool operator==(const StringField &) const = default;
};

struct NumberField : FieldBase {
  std::optional<double> minimum;
  std::optional<double> maximum;
  std::optional<double> defaultValue;

  bool operator==(const NumberField &) const = default;
};

struct IntegerField : FieldBase {
  std::optional<double> minimum;
  std::optional<double> maximum;
  std::optional<double> defaultValue;

  bool operator==(const IntegerField &) const = default;
};

struct BooleanField : FieldBase {
  std::optional<bool> defaultValue;

  bool operator==(const BooleanField &) const = default;
};

struct MultiselectField : FieldBase {
  std::vector<Option> options;
  std::optional<int64_t> minItems;
  std::optional<int64_t> maxItems;
  std::optional<bool> custom;
  std::optional<std::vector<std::string>> defaultValue;

  bool operator==(const MultiselectField &) const = default;
};

struct ExternalField {
  std::string key;
  std::string url;
  std::optional<std::string> title;
  std::optional<std::string> description;

  bool operator==(const ExternalField &) const = default;
};

using Field = std::variant<StringField, NumberField, IntegerField, BooleanField, MultiselectField, ExternalField>;

// Schema.NonEmptyArray(Field).
struct Fields {
  std::vector<Field> items;

  bool operator==(const Fields &) const = default;
};

struct Info {
  ID id;
  std::string sessionID;
  std::string title;
  std::optional<Metadata> metadata;
  Fields fields;

  bool operator==(const Info &) const = default;
};

using Value = std::variant<std::string, double, bool, std::vector<std::string>>;
using Answer = std::map<std::string, Value>;

struct Pending {
  bool operator==(const Pending &) const = default;
};

struct Answered {
  Answer answer;

  bool operator==(const Answered &) const = default;
};

struct Cancelled {
  std::optional<std::string> message;

  bool operator==(const Cancelled &) const = default;
};

using State = std::variant<Pending, Answered, Cancelled>;

struct Detail {
  Info info;
  State state;

  bool operator==(const Detail &) const = default;
};

struct Reply {
  Answer answer;

  bool operator==(const Reply &) const = default;
};

struct CreatedData {
  Info form;
};

struct RepliedData {
  ID id;
  std::string sessionID;
  Answer answer;
};

struct CancelledData {
  ID id;
  std::string sessionID;
};

namespace events {

const event::Definition &Created();
const event::Definition &Replied();
const event::Definition &Cancelled();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::form

namespace lazycode::schema {

template <>
struct Codec<form::Option> {
  static form::Option decode(const Json &value);
  static Json encode(const form::Option &value);
};

template <>
struct Codec<form::When> {
  static form::When decode(const Json &value);
  static Json encode(const form::When &value);
};

template <>
struct Codec<form::Field> {
  static form::Field decode(const Json &value);
  static Json encode(const form::Field &value);
};

template <>
struct Codec<form::Fields> {
  static form::Fields decode(const Json &value);
  static Json encode(const form::Fields &value);
};

template <>
struct Codec<form::Info> {
  static form::Info decode(const Json &value);
  static Json encode(const form::Info &value);
};

template <>
struct Codec<form::Value> {
  static form::Value decode(const Json &value);
  static Json encode(const form::Value &value);
};

template <>
struct Codec<form::State> {
  static form::State decode(const Json &value);
  static Json encode(const form::State &value);
};

template <>
struct Codec<form::Detail> {
  static form::Detail decode(const Json &value);
  static Json encode(const form::Detail &value);
};

template <>
struct Codec<form::Reply> {
  static form::Reply decode(const Json &value);
  static Json encode(const form::Reply &value);
};

}  // namespace lazycode::schema
