#pragma once

#include <vector>

#include "schema/event.hpp"

namespace lazycode::schema::tui_event {

inline constexpr int64_t defaultToastDuration = 5000;

namespace events {

const event::Definition &PromptAppend();
const event::Definition &CommandExecute();
const event::Definition &ToastShow();
const event::Definition &SessionSelect();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::tui_event
