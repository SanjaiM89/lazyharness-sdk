#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::event_logger {

// The explicitly listed event types that EventLogger logs.
const std::vector<std::string_view> &eventTypes();
bool logs(std::string_view type);

// One structured `Effect.logInfo("event", { event })` entry.
struct Entry {
  std::string message;
  Json fields;

  bool operator==(const Entry &) const = default;
};

using Log = std::function<void(const Entry &)>;
using Listener = std::function<void(const Json &event)>;
// Models Bus.listen: registers a listener and returns its unsubscribe function.
using Subscribe = std::function<std::function<void()>(Listener)>;

// Owns the unsubscribe function the way Effect's layer finalizer does.
class Subscription {
 public:
  Subscription() = default;
  explicit Subscription(std::function<void()> unsubscribe);

  Subscription(Subscription &&other) noexcept;
  Subscription &operator=(Subscription &&other) noexcept;
  Subscription(const Subscription &) = delete;
  Subscription &operator=(const Subscription &) = delete;
  ~Subscription();

  void close();
  [[nodiscard]] bool active() const { return static_cast<bool>(unsubscribe_); }

 private:
  std::function<void()> unsubscribe_;
};

// Passes a single event through the logger's type filter.
bool handle(const Json &event, const Log &log);

// Subscribes to the bus, logging only listed event types.
Subscription listen(const Subscribe &subscribe, Log log);

}  // namespace lazycode::schema::event_logger
