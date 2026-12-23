#pragma once

#include <string_view>

#include "schema/codec.hpp"

namespace lazycode::schema::session_legacy {

// Upgrades a durable event payload by event type.
Json event(std::string_view type, const Json &data);

// Upgrades a projected message's data by message type.
Json message(const Json &type, const Json &data);

// Upgrades complete messages, such as those in an exported session, before
// decoding.
Json messages(const Json &values);

// Upgrades an assistant content part written before v2.1.
Json part(const Json &value);

}  // namespace lazycode::schema::session_legacy
