#include "schema/tui_event.hpp"

namespace lazycode::schema::tui_event {
namespace {

event::Field toastDuration() {
  event::Field field = event::field<int64_t>("duration");
  const auto decode = field.decode;
  field.decode = [decode](const Json &value) -> Result<Json, DecodeError> {
    auto decoded = decode(value);
    if (!decoded) return decoded;
    if (decoded.value().get<int64_t>() <= 0)
      return Result<Json, DecodeError>::err(DecodeError{{Issue{"duration", "expected a positive integer"}}});
    return decoded;
  };
  field.decodingDefault = defaultToastDuration;
  return field;
}

}  // namespace

namespace events {

const event::Definition &PromptAppend() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "tui.prompt.append",
      .schema = {event::field<std::string>("text")},
  });
  return definition;
}

const event::Definition &CommandExecute() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "tui.command.execute",
      .schema = {event::field<std::string>("command")},
  });
  return definition;
}

const event::Definition &ToastShow() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "tui.toast.show",
      .schema = {event::optionalField<std::string>("title"), event::field<std::string>("message"),
                 event::field<std::string>("variant"), toastDuration()},
  });
  return definition;
}

const event::Definition &SessionSelect() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "tui.session.select",
      .schema = {event::field<std::string>("sessionID")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions =
      event::inventory({PromptAppend(), CommandExecute(), ToastShow(), SessionSelect()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::tui_event
