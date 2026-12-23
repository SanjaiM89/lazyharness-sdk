#pragma once

#include <string_view>
#include <vector>

#include "schema/event.hpp"

namespace lazycode::schema::tui_event {

inline constexpr int64_t defaultToastDuration = 5000;

enum class ToastVariant { info, success, warning, error };
std::string_view toString(ToastVariant value);

namespace events {

const event::Definition &PromptAppend();
const event::Definition &CommandExecute();
const event::Definition &ToastShow();
const event::Definition &SessionSelect();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::tui_event

namespace lazycode::schema {

template <>
struct Codec<tui_event::ToastVariant> {
  static tui_event::ToastVariant decode(const Json &value);
  static Json encode(tui_event::ToastVariant value);
};

}  // namespace lazycode::schema
