#include "protocol/api_registry.hpp"

#include <utility>

#include "protocol/groups/agent.hpp"
#include "protocol/groups/command.hpp"
#include "protocol/groups/config.hpp"
#include "protocol/groups/credential.hpp"
#include "protocol/groups/debug.hpp"
#include "protocol/groups/event.hpp"
#include "protocol/groups/experimental.hpp"
#include "protocol/groups/flag.hpp"
#include "protocol/groups/form.hpp"
#include "protocol/groups/fs.hpp"
#include "protocol/groups/generate.hpp"
#include "protocol/groups/integration.hpp"
#include "protocol/groups/location.hpp"
#include "protocol/groups/mcp.hpp"
#include "protocol/groups/message.hpp"
#include "protocol/groups/migration.hpp"
#include "protocol/groups/model.hpp"
#include "protocol/groups/permission.hpp"
#include "protocol/groups/plugin.hpp"
#include "protocol/groups/project.hpp"
#include "protocol/groups/provider.hpp"
#include "protocol/groups/pty.hpp"
#include "protocol/groups/reference.hpp"
#include "protocol/groups/rpc.hpp"
#include "protocol/groups/server.hpp"
#include "protocol/groups/session.hpp"
#include "protocol/groups/shell.hpp"
#include "protocol/groups/skill.hpp"
#include "protocol/groups/usage.hpp"
#include "protocol/groups/vcs.hpp"
#include "protocol/groups/voice.hpp"
#include "protocol/groups/websearch.hpp"
#include "protocol/groups/worktree.hpp"

namespace lazycode::protocol {

Api makeApi(Group eventGroup) {
  using namespace groups;
  Api api;
  api.add(makeServerGroup());
  api.add(makeDebugGroup());
  api.add(makeMigrationGroup());
  api.add(makeWorktreeGroup());
  api.add(makeGenerateGroup());
  api.add(makeVoiceGroup());
  api.add(makeExperimentalGroup());
  api.add(makeCredentialGroup());
  api.add(makeProjectGroup());
  api.add(makeAgentGroup());
  api.add(makePluginGroup());
  api.add(makeModelGroup());
  api.add(makeProviderGroup());
  api.add(makeIntegrationGroup());
  api.add(makeWebSearchGroup());
  api.add(makeUsageGroup());
  api.add(makeFlagGroup());
  api.add(makeFileSystemGroup());
  api.add(makeCommandGroup());
  api.add(makeSkillGroup());
  api.add(makeRpcGroup());
  api.add(std::move(eventGroup));
  api.add(makePtyGroup());
  api.add(makeShellGroup());
  api.add(makeReferenceGroup());
  api.add(makeVcsGroup());
  api.add(makeLocationGroup());
  api.add(makeMcpGroup());
  api.add(makeFormGroup());
  api.add(makePermissionGroup());
  api.add(makeSessionGroup());
  api.add(makeMessageGroup());
  api.add(makeConfigGroup());
  return api;
}

Api makeDefaultApi() {
  using namespace groups;
  Api api = makeApi(makeEventGroup());
  return api;
}

}  // namespace lazycode::protocol
