#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/config/model.hpp"
#include "schema/config/policy.hpp"

namespace lazycode::schema::config::experimental {

struct VideoGenerate {
  std::optional<config::model::Selection> model;
  std::optional<int64_t> duration;

  bool operator==(const VideoGenerate &) const = default;
};

struct ImageGenerate {
  std::optional<config::model::Selection> model;

  bool operator==(const ImageGenerate &) const = default;
};

struct Info {
  std::optional<bool> portable_shell_scanner;
  std::optional<bool> codemode_vm;
  std::optional<bool> session_tools;
  std::optional<bool> all_flags;
  // One entry per key in the flag registry.
  std::map<std::string, std::optional<bool>> flags;
  std::optional<std::variant<bool, VideoGenerate>> video_generate;
  std::optional<bool> part_rows;
  std::optional<std::variant<bool, ImageGenerate>> image_generate;
  std::optional<int64_t> subagent_depth;
  // A duration string, or false to never unload.
  std::optional<std::variant<std::string, bool>> location_idle_timeout;
  // Relay URLs, or false (or an empty list) to disable relays.
  std::optional<std::variant<std::vector<std::string>, bool>> machine_relays;
  std::optional<std::vector<config::policy::Info>> policies;

  bool operator==(const Info &) const = default;
};

}  // namespace lazycode::schema::config::experimental

namespace lazycode::schema {

template <>
struct Codec<config::experimental::Info> {
  static config::experimental::Info decode(const Json &value);
  static Json encode(const config::experimental::Info &value);
};

}  // namespace lazycode::schema
