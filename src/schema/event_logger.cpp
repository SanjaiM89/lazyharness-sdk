#include "schema/event_logger.hpp"

#include <memory>

namespace lazycode::schema::event_logger {

const std::vector<std::string_view> &eventTypes() {
  static const std::vector<std::string_view> types = {
      "agent.updated",
      "provider.updated",
      "model.updated",
      "command.updated",
      "config.updated",
  };
  return types;
}

bool logs(std::string_view type) {
  for (const std::string_view listed : eventTypes()) {
    if (listed == type) return true;
  }
  return false;
}

Subscription::Subscription(std::function<void()> unsubscribe) : unsubscribe_(std::move(unsubscribe)) {}

Subscription::Subscription(Subscription &&other) noexcept : unsubscribe_(std::move(other.unsubscribe_)) {
  other.unsubscribe_ = nullptr;
}

Subscription &Subscription::operator=(Subscription &&other) noexcept {
  if (this != &other) {
    close();
    unsubscribe_ = std::move(other.unsubscribe_);
    other.unsubscribe_ = nullptr;
  }
  return *this;
}

Subscription::~Subscription() { close(); }

void Subscription::close() {
  if (!unsubscribe_) return;
  auto unsubscribe = std::move(unsubscribe_);
  unsubscribe_ = nullptr;
  unsubscribe();
}

bool handle(const Json &event, const Log &log) {
  if (!event.is_object()) return false;
  const auto found = event.find("type");
  if (found == event.end() || !found->is_string()) return false;
  if (!logs(found->get<std::string>())) return false;
  if (log) {
    Json fields = Json::object();
    fields["event"] = event;
    log(Entry{"event", std::move(fields)});
  }
  return true;
}

Subscription listen(const Subscribe &subscribe, Log log) {
  auto logger = std::make_shared<Log>(std::move(log));
  return Subscription(subscribe([logger](const Json &event) { handle(event, *logger); }));
}

}  // namespace lazycode::schema::event_logger
