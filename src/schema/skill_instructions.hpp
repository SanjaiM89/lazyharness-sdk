#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "schema/instructions.hpp"
#include "schema/permission_policy.hpp"
#include "schema/skill.hpp"

namespace lazycode::schema::skill_instructions {

struct Summary {
  std::string id;
  std::string name;
  std::string description;

  bool operator==(const Summary &) const = default;
};

std::vector<std::string> entries(const std::vector<Summary> &skills);
std::string render(const std::vector<Summary> &skills);
std::string update(const std::vector<Summary> &previous, const std::vector<Summary> &current);

// Builds the `core/skill-guidance` source from the skills the policy allows.
::lazycode::util::instructions::List load(const std::vector<::lazycode::schema::skill::Info> &skills,
                                          const permission_policy::Policy &policy);

// Injected equivalent of the SkillInstructions service: `list` supplies the
// current skills and `load` builds guidance from those the policy allows.
struct Service {
  std::function<std::vector<::lazycode::schema::skill::Info>()> list;

  ::lazycode::util::instructions::List load(const permission_policy::Policy &policy) const;
};

}  // namespace lazycode::schema::skill_instructions

namespace lazycode::schema {

template <>
struct Codec<skill_instructions::Summary> {
  static skill_instructions::Summary decode(const Json &value);
  static Json encode(const skill_instructions::Summary &value);
};

}  // namespace lazycode::schema
