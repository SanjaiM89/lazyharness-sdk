#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"

namespace lazycode::schema::websearch {

using ID = std::string;

struct Provider {
  ID id;
  std::string name;

  bool operator==(const Provider &) const = default;
};

struct Input {
  std::string query;
  std::optional<ID> providerID;

  bool operator==(const Input &) const = default;
};

struct ProviderInput {
  std::string query;

  bool operator==(const ProviderInput &) const = default;
};

struct Result {
  std::string url;
  std::optional<std::string> title;
  std::optional<std::string> content;
  struct Time {
    // Publication time in milliseconds since the Unix epoch.
    std::optional<double> published;

    bool operator==(const Time &) const = default;
  } time;

  bool operator==(const Result &) const = default;
};

struct Response {
  ID providerID;
  std::vector<Result> results;

  bool operator==(const Response &) const = default;
};

namespace events {

const event::Definition &Updated();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::websearch

namespace lazycode::schema {

template <>
struct Codec<websearch::Provider> {
  static websearch::Provider decode(const Json &value);
  static Json encode(const websearch::Provider &value);
};

template <>
struct Codec<websearch::Input> {
  static websearch::Input decode(const Json &value);
  static Json encode(const websearch::Input &value);
};

template <>
struct Codec<websearch::Result> {
  static websearch::Result decode(const Json &value);
  static Json encode(const websearch::Result &value);
};

template <>
struct Codec<websearch::Response> {
  static websearch::Response decode(const Json &value);
  static Json encode(const websearch::Response &value);
};

}  // namespace lazycode::schema
