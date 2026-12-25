#include "util/session_inbox_plan.hpp"

#include <utility>

namespace lazycode::util::session_inbox_plan {

Boundary plan(const std::vector<Promotion> &pending, Reach reach) {
  std::vector<Promotion> steers;
  for (const auto &item : pending) {
    if (item.delivery == Delivery::steer) steers.push_back(item);
  }

  std::vector<Promotion> prompts;
  for (const auto &item : steers) {
    if (!item.isPrompt()) break;
    prompts.push_back(item);
  }

  std::optional<Promotion> control;
  for (const auto &item : steers) {
    if (item.isControl()) {
      control = item;
      break;
    }
  }

  // A move changes the context's Location: never pull compaction across it.
  if (control && (prompts.empty() || control->type == Promotion::Type::compaction)) {
    return Control{*control};
  }
  if (!prompts.empty()) return Promote{std::move(prompts)};

  std::optional<Promotion> queued;
  for (const auto &item : pending) {
    if (item.delivery == Delivery::queue) {
      queued = item;
      break;
    }
  }
  if (!queued) return Empty{};
  if (queued->isPrompt()) {
    return reach == Reach::input ? Boundary(Promote{{*queued}}) : Boundary(Parked{});
  }
  return reach == Reach::steer ? Boundary(Parked{}) : Boundary(Control{*queued});
}

bool drainable(const Boundary &boundary) {
  return std::holds_alternative<Control>(boundary) || std::holds_alternative<Promote>(boundary);
}

std::optional<Promotion> head(const Boundary &boundary) {
  if (const auto *control = std::get_if<Control>(&boundary)) return control->item;
  if (const auto *promote = std::get_if<Promote>(&boundary)) {
    if (!promote->items.empty()) return promote->items.front();
  }
  return std::nullopt;
}

}  // namespace lazycode::util::session_inbox_plan
