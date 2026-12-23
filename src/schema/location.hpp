#pragma once

#include <optional>
#include <string>

#include "schema/codec.hpp"

namespace lazycode::schema::location {

// AbsolutePath and RelativePath are branded strings without runtime checks.
using AbsolutePath = std::string;

struct Ref {
  AbsolutePath directory;
  std::optional<std::string> workspaceID;

  bool operator==(const Ref &) const = default;
};

struct PublicRef {
  AbsolutePath directory;

  bool operator==(const PublicRef &) const = default;
};

struct ProjectRef {
  std::string id;
  AbsolutePath directory;
  AbsolutePath canonical;

  bool operator==(const ProjectRef &) const = default;
};

struct Info {
  AbsolutePath directory;
  std::optional<std::string> workspaceID;
  ProjectRef project;

  bool operator==(const Info &) const = default;
};

struct PublicInfo {
  AbsolutePath directory;
  ProjectRef project;

  bool operator==(const PublicInfo &) const = default;
};

// Every location-scoped success wraps its data: { location, data }.
template <class T>
struct Response {
  PublicRef location;
  T data;

  bool operator==(const Response &) const = default;
};

PublicRef publicRef(const Ref &ref);
PublicInfo publicInfo(const Info &info);
Ref refFromInfo(const Info &info);

}  // namespace lazycode::schema::location

namespace lazycode::schema {

template <>
struct Codec<location::Ref> {
  static location::Ref decode(const Json &value);
  static Json encode(const location::Ref &value);
};

template <>
struct Codec<location::PublicRef> {
  static location::PublicRef decode(const Json &value);
  static Json encode(const location::PublicRef &value);
};

template <>
struct Codec<location::ProjectRef> {
  static location::ProjectRef decode(const Json &value);
  static Json encode(const location::ProjectRef &value);
};

template <>
struct Codec<location::Info> {
  static location::Info decode(const Json &value);
  static Json encode(const location::Info &value);
};

template <>
struct Codec<location::PublicInfo> {
  static location::PublicInfo decode(const Json &value);
  static Json encode(const location::PublicInfo &value);
};

template <class T>
struct Codec<location::Response<T>> {
  static location::Response<T> decode(const Json &value) {
    ObjectDecoder fields(value);
    return location::Response<T>{fields.required<location::PublicRef>("location"), fields.required<T>("data")};
  }
  static Json encode(const location::Response<T> &value) {
    Json out = Json::object();
    out["location"] = encodeValue(value.location);
    out["data"] = encodeValue(value.data);
    return out;
  }
};

}  // namespace lazycode::schema
