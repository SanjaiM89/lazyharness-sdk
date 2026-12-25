#pragma once

#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "schema/automation.hpp"
#include "schema/codec.hpp"

namespace lazycode::schema::automation_event {

using OrderedJson = nlohmann::ordered_json;

// One event update received from an MCP Events subscription.
struct Message {
  struct Event {
    std::string eventId;
    std::string timestamp;
    OrderedJson data = OrderedJson::object();
  } event;
};

// The script input for an event trigger: the event ID, timestamp and data,
// in that order.
OrderedJson input(const Message &message);

// Previews the first nonempty top-level string in server-defined event data:
// description, summary, then title. Every field is collapsed to one line and
// bounded by UTF-16 code units.
std::string description(std::string_view name, const automation::Trigger &trigger);
std::string description(std::string_view name, const automation::Trigger &trigger, const Json &data);
std::string description(std::string_view name, const automation::Trigger &trigger, const OrderedJson &data);

// Escapes fence characters and line separators inside JSON strings without
// changing the decoded event.
std::string prompt(std::string_view text, const Message &message);

}  // namespace lazycode::schema::automation_event
