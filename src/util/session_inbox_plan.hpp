#pragma once

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/session_inbox.hpp"

namespace lazycode::util::session_inbox_plan {

using Delivery = schema::session_inbox::Delivery;

enum class Reach { steer, control, input };

struct Promotion {
  enum class Type { user, synthetic, compaction, move };

  std::string id;
  Type type = Type::user;
  Delivery delivery = Delivery::steer;
  std::optional<schema::session_inbox::MovePayload> payload;

  bool operator==(const Promotion &) const = default;

  [[nodiscard]] bool isPrompt() const { return type == Type::user || type == Type::synthetic; }
  [[nodiscard]] bool isControl() const { return !isPrompt(); }
};

struct Control {
  Promotion item;
  bool operator==(const Control &) const = default;
};

struct Promote {
  std::vector<Promotion> items;
  bool operator==(const Promote &) const = default;
};

struct Parked {
  bool operator==(const Parked &) const = default;
};

struct Empty {
  bool operator==(const Empty &) const = default;
};

using Boundary = std::variant<Control, Promote, Parked, Empty>;

Boundary plan(const std::vector<Promotion> &pending, Reach reach);
bool drainable(const Boundary &boundary);
std::optional<Promotion> head(const Boundary &boundary);

}  // namespace lazycode::util::session_inbox_plan
