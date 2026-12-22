#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"
#include "schema/model.hpp"
#include "schema/permission.hpp"
#include "schema/provider.hpp"

namespace lazycode::schema::agent {

using ID = std::string;
using Name = std::string;
using Color = std::string;

enum class Mode { subagent, primary, all };
std::string_view toString(Mode value);
std::optional<Mode> modeFromString(std::string_view value);

// A string is introduced as instructions while selected; the struct sends both
// texts exactly as written.
struct Instructions {
  std::string selected;
  std::string unselected;

  bool operator==(const Instructions &) const = default;
};

using InstructionText = std::variant<std::string, Instructions>;

struct Info {
  ID id;
  Name name;
  std::optional<model::Ref> model;
  provider::Request request;
  std::optional<std::string> system;
  std::optional<InstructionText> instructions;
  std::optional<std::string> description;
  Mode mode = Mode::primary;
  bool hidden = false;
  std::optional<Color> color;
  std::optional<int64_t> steps;
  permission::Ruleset permissions;

  bool operator==(const Info &) const = default;
};

Info defaultInfo(const ID &id);

namespace events {

const event::Definition &Updated();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::agent

namespace lazycode::schema {

template <>
struct Codec<agent::Mode> {
  static agent::Mode decode(const Json &value);
  static Json encode(agent::Mode value);
};

template <>
struct Codec<agent::Instructions> {
  static agent::Instructions decode(const Json &value);
  static Json encode(const agent::Instructions &value);
};

template <>
struct Codec<agent::Info> {
  static agent::Info decode(const Json &value);
  static Json encode(const agent::Info &value);
};

}  // namespace lazycode::schema
