#pragma once

#include <string>

#include "schema/session_message.hpp"

namespace lazycode::util::live_text {

void set(const std::string &messageID, const std::string &text);
void append(const std::string &messageID, const std::string &delta);
void clear(const std::string &messageID);

schema::session_message::Info overlay(const schema::session_message::Info &message);
schema::session_message::MediaInfo overlay(const schema::session_message::MediaInfo &message);

}  // namespace lazycode::util::live_text
