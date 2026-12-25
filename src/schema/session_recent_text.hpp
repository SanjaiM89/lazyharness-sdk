#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "schema/session_message.hpp"
#include "schema/session_stored.hpp"
#include "schema/tool.hpp"

namespace lazycode::schema::session_recent_text {

// The text of the messages a summary compaction kept verbatim.
std::string kept(const session_message::CompactionCompleted &message);

// One message as the recent, verbatim part of a summary shows it. Empty for
// messages that part leaves out.
std::string messageToText(const session_message::Info &message);
std::string messageToText(const session_stored::User &message);

std::string truncateToolOutput(std::string_view value);

std::string serializeToolContent(const std::vector<tool::Content> &content);

}  // namespace lazycode::schema::session_recent_text
