#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>
#include <vector>

#include "schema/agent.hpp"
#include "schema/command.hpp"
#include "schema/config.hpp"
#include "schema/event_logger.hpp"
#include "schema/mcp_event.hpp"
#include "schema/model.hpp"
#include "schema/provider.hpp"

using namespace lazycode::schema;
using lazycode::Result;

namespace {

// A synchronous stand-in for Bus.Service; unsubscribe deactivates the listener
// the way the Effect bus subscription does.
class FakeBus {
 public:
  event_logger::Subscribe subscribe() {
    return [this](event_logger::Listener listener) {
      auto entry = std::make_shared<ListenerEntry>(ListenerEntry{std::move(listener), true});
      listeners_.push_back(entry);
      return [entry]() { entry->active = false; };
    };
  }

  void publish(const Json &event) {
    for (const auto &entry : listeners_) {
      if (entry->active) entry->listener(event);
    }
  }

  std::size_t activeListeners() const {
    std::size_t count = 0;
    for (const auto &entry : listeners_) {
      if (entry->active) ++count;
    }
    return count;
  }

 private:
  struct ListenerEntry {
    event_logger::Listener listener;
    bool active = true;
  };
  std::vector<std::shared_ptr<ListenerEntry>> listeners_;
};

Json eventFrom(const event::Definition &definition, const Json &data, double created) {
  static int nextID = 0;
  const Json payload = Json{
      {"id", "evt_event_logger_" + std::to_string(++nextID)},
      {"created", created},
      {"type", definition.type()},
      {"data", data},
  };
  auto encoded = definition.encodePayload(payload);
  REQUIRE(encoded.is_object());
  return encoded;
}

}  // namespace

TEST_CASE("logs explicitly listed updated events", "[event-logger]") {
  std::vector<event_logger::Entry> output;
  FakeBus bus;
  {
    auto subscription = event_logger::listen(bus.subscribe(), [&output](const event_logger::Entry &entry) {
      output.push_back(entry);
    });
    REQUIRE(bus.activeListeners() == 1);
    const Json empty = Json::object();
    bus.publish(eventFrom(agent::events::Updated(), empty, 1));
    bus.publish(eventFrom(provider::events::Updated(), empty, 2));
    bus.publish(eventFrom(model::events::Updated(), empty, 3));
    bus.publish(eventFrom(command::events::Updated(), empty, 4));
    bus.publish(eventFrom(config::events::Updated(), empty, 5));
    bus.publish(eventFrom(mcp_event::events::StatusChanged(), Json{{"server", "example"}}, 6));
    const event::Definition unlisted = event::ephemeral(event::Input{.type = "test.updated"});
    bus.publish(eventFrom(unlisted, empty, 7));
    REQUIRE(output.size() == 5);
    const std::vector<std::string> expected = {
        "agent.updated",
        "provider.updated",
        "model.updated",
        "command.updated",
        "config.updated",
    };
    for (std::size_t index = 0; index < expected.size(); ++index) {
      CHECK(output[index].message == "event");
      CHECK(output[index].fields.at("event").at("type") == expected[index]);
    }
  }
  CHECK(bus.activeListeners() == 0);
  const std::size_t logged = output.size();
  bus.publish(eventFrom(agent::events::Updated(), Json::object(), 8));
  CHECK(output.size() == logged);
}

TEST_CASE("logs only the exact listed event types", "[event-logger]") {
  CHECK(event_logger::logs("agent.updated"));
  CHECK(event_logger::logs("provider.updated"));
  CHECK(event_logger::logs("model.updated"));
  CHECK(event_logger::logs("command.updated"));
  CHECK(event_logger::logs("config.updated"));
  CHECK_FALSE(event_logger::logs("mcp.status.changed"));
  CHECK_FALSE(event_logger::logs("test.updated"));
  CHECK_FALSE(event_logger::logs(""));

  int calls = 0;
  const auto log = [&calls](const event_logger::Entry &) { ++calls; };
  CHECK_FALSE(event_logger::handle(Json{{"type", "test.updated"}}, log));
  CHECK_FALSE(event_logger::handle(Json{{"type", 1}}, log));
  CHECK_FALSE(event_logger::handle(Json::array(), log));
  CHECK(calls == 0);
  CHECK(event_logger::handle(Json{{"type", "config.updated"}, {"id", "evt_1"}}, log));
  CHECK(calls == 1);
}

TEST_CASE("subscription close is one-shot and moves its unsubscribe", "[event-logger]") {
  int unsubscribed = 0;
  event_logger::Subscription first([&unsubscribed]() { ++unsubscribed; });
  CHECK(first.active());
  event_logger::Subscription second = std::move(first);
  CHECK_FALSE(first.active());
  CHECK(second.active());
  second.close();
  CHECK(unsubscribed == 1);
  CHECK_FALSE(second.active());
  second.close();
  CHECK(unsubscribed == 1);
  event_logger::Subscription target([&unsubscribed]() { ++unsubscribed; });
  target = event_logger::Subscription([&unsubscribed]() { ++unsubscribed; });
  CHECK(unsubscribed == 2);
  target = std::move(second);
  CHECK(unsubscribed == 3);
  CHECK_FALSE(target.active());
}
