#pragma once

#include <optional>
#include <string>

#include "schema/session_message.hpp"

namespace lazycode::util::live_tool_metadata {

void set(const std::string &messageID, const std::string &callID,
         const schema::session_message::Metadata &metadata);
void clear(const std::string &messageID, std::optional<std::string> callID = std::nullopt);

schema::session_message::Info overlay(const schema::session_message::Info &message);
schema::session_message::MediaInfo overlay(const schema::session_message::MediaInfo &message);

}  // namespace lazycode::util::live_tool_metadata
