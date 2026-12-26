#pragma once

#include <functional>
#include <optional>
#include <string>
#include <variant>

#include "schema/session_errors.hpp"
#include "schema/skill.hpp"
#include "util/result.hpp"

namespace lazycode::schema::session_skill {

// The Skill.Service methods SessionSkill.get reads. `instructions` fails with
// the upstream Skill.LoadError message string.
struct SkillService {
  std::function<std::optional<skill::Info>(const skill::ID &id)> get;
  std::function<Result<std::string, std::string>(const skill::ID &id)> instructions;
};

// SkillNotFoundError when no skill has the ID, otherwise the skill body load
// failure message.
using GetError = std::variant<session_errors::SkillNotFoundError, std::string>;

// Awaits plugin activation, resolves the session's Skill.Service, looks up the
// skill and returns it with its instructions as content. A missing skill
// yields Session.SkillNotFoundError naming the requested ID; instruction load
// failures propagate.
Result<skill::Info, GetError> get(const skill::ID &skillID, const std::function<void()> &awaitActivation,
                                  const std::function<SkillService()> &resolveSkills);

}  // namespace lazycode::schema::session_skill
