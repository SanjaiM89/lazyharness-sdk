#include "schema/agent_instructions.hpp"

#include <utility>
#include <variant>

namespace lazycode::schema::agent_instructions {

namespace ag = ::lazycode::schema::agent;
namespace inst = ::lazycode::util::instructions;

std::optional<Selected> selected(const ag::Info &agent) {
  if (!agent.instructions) return std::nullopt;
  if (std::holds_alternative<std::string>(*agent.instructions)) {
    const std::string &instructions = std::get<std::string>(*agent.instructions);
    return Selected{
        agent.id,
        "You are the " + agent.name + " agent. Follow these instructions while you are the " + agent.name +
            " agent:\n\n" + instructions,
        "You are no longer the " + agent.name +
            " agent. Stop following the instructions you were given as the " + agent.name +
            " agent. Keep following anything the user asked for.",
        "Your instructions as the " + agent.name + " agent changed. These replace the previous ones:\n\n" +
            instructions,
    };
  }
  const ag::Instructions &instructions = std::get<ag::Instructions>(*agent.instructions);
  return Selected{agent.id, instructions.selected, instructions.unselected, instructions.selected};
}

inst::List make(const ag::Info &agent) {
  const std::optional<Selected> current = selected(agent);
  const std::string id = agent.id;
  inst::Definition<Selected> definition{
      .key = "core/agent",
      .read =
          [current]() -> inst::ReadValue<Selected> {
        if (!current) return inst::removed;
        return *current;
      },
      .initial = [](const Selected &value) { return value.active; },
      .changed =
          [](const Selected &previous, const Selected &value) -> std::optional<std::string> {
        if (previous.id != value.id) return previous.inactive + "\n\n" + value.active;
        if (previous.active == value.active) return std::nullopt;
        return value.changed;
      },
      .removed =
          [id](const Selected &previous) -> std::optional<std::string> {
        if (previous.id == id) return std::nullopt;
        return previous.inactive;
      },
  };
  return inst::make(std::move(definition));
}

}  // namespace lazycode::schema::agent_instructions

namespace lazycode::schema {
namespace ai = agent_instructions;

ai::Selected Codec<ai::Selected>::decode(const Json &value) {
  ObjectDecoder fields(value);
  ai::Selected out;
  out.id = fields.required<std::string>("id");
  out.active = fields.required<std::string>("active");
  out.inactive = fields.required<std::string>("inactive");
  out.changed = fields.required<std::string>("changed");
  return out;
}

Json Codec<ai::Selected>::encode(const ai::Selected &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["active"] = value.active;
  out["inactive"] = value.inactive;
  out["changed"] = value.changed;
  return out;
}

}  // namespace lazycode::schema
