#include "protocol/groups/skill.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makeSkillGroup() {
  Group group{"server.skill", "skill", "Experimental skill routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/skill",
      .operationId = "skill.list",
      .summary = "List skills",
      .description = "Retrieve currently registered skills.",
      .tags = {"skill"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Array<Skill.Info>>",
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/skill/:skillID/file/*",
      .operationId = "experimental.skill.file",
      .summary = "Read skill file",
      .description = "Read one file of a skill, loading it when the skill serves it on demand. SKILL.md "
                     "returns the body without frontmatter. Experimental: may change without compatibility "
                     "guarantees.",
      .tags = {"experimental"},
      .params = {{"skillID", "Skill.ID"}},
      .query = {locationQueryParameter()},
      .success = "Uint8Array",
      .successContentType = "application/octet-stream",
      .errors = {"SkillNotFoundError", "FileNotFoundError", "SkillLoadError"},
  });
  return group;
}

}  // namespace lazycode::protocol::groups
