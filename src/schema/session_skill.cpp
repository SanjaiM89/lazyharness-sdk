#include "schema/session_skill.hpp"

#include <utility>

namespace lazycode::schema::session_skill {

Result<skill::Info, GetError> get(const skill::ID &skillID, const std::function<void()> &awaitActivation,
                                  const std::function<SkillService()> &resolveSkills) {
  if (awaitActivation) awaitActivation();
  const SkillService skills = resolveSkills();
  std::optional<skill::Info> skill;
  if (skills.get) skill = skills.get(skillID);
  if (!skill) {
    return Result<skill::Info, GetError>::err(session_errors::SkillNotFoundError{skillID});
  }
  Result<std::string, std::string> content =
      skills.instructions ? skills.instructions(skill->id) : Result<std::string, std::string>::ok("");
  if (!content.hasValue()) {
    return Result<skill::Info, GetError>::err(std::move(content.error()));
  }
  skill::Info out = std::move(*skill);
  out.content = std::move(content.value());
  return Result<skill::Info, GetError>::ok(std::move(out));
}

}  // namespace lazycode::schema::session_skill
