#include "schema/event_manifest.hpp"

#include <utility>

#include "schema/agent.hpp"
#include "schema/artifact.hpp"
#include "schema/command.hpp"
#include "schema/config.hpp"
#include "schema/credential.hpp"
#include "schema/filesystem.hpp"
#include "schema/filesystem_v1.hpp"
#include "schema/form.hpp"
#include "schema/installation_event.hpp"
#include "schema/integration.hpp"
#include "schema/job.hpp"
#include "schema/legacy_event.hpp"
#include "schema/location_event.hpp"
#include "schema/lsp_event.hpp"
#include "schema/mcp_event.hpp"
#include "schema/model.hpp"
#include "schema/models_dev.hpp"
#include "schema/permission.hpp"
#include "schema/persistent_pty.hpp"
#include "schema/plugin.hpp"
#include "schema/project.hpp"
#include "schema/provider.hpp"
#include "schema/pty.hpp"
#include "schema/push.hpp"
#include "schema/reference.hpp"
#include "schema/server_event.hpp"
#include "schema/session_asset.hpp"
#include "schema/session_event.hpp"
#include "schema/session_status_event.hpp"
#include "schema/shell.hpp"
#include "schema/skill.hpp"
#include "schema/tui_event.hpp"
#include "schema/vcs_event.hpp"
#include "schema/websearch.hpp"
#include "schema/workspace_event.hpp"
#include "schema/worktree.hpp"
#include "schema/worktree_event.hpp"

namespace lazycode::schema::event_manifest {
namespace {

using DefinitionsList = std::vector<event::Definition>;

template <class... Lists>
DefinitionsList join(const Lists &...lists) {
  DefinitionsList out;
  (out.insert(out.end(), lists.begin(), lists.end()), ...);
  return event::inventory(std::move(out));
}

const DefinitionsList &foundationDefinitions() {
  static const DefinitionsList definitions = join(
      location_event::events::Definitions(),
      models_dev::events::Definitions(),
      credential::events::Definitions(),
      integration::events::Definitions(),
      provider::events::Definitions(),
      model::events::Definitions(),
      agent::events::Definitions(),
      session_event::Definitions()
  );
  return definitions;
}

const DefinitionsList &featureDefinitions() {
  static const DefinitionsList definitions = join(
      filesystem::events::Definitions(),
      reference::events::Definitions(),
      permission::events::Definitions(),
      plugin::events::Definitions(),
      project::events::Definitions(),
      worktree::events::Definitions(),
      command::events::Definitions(),
      config::events::Definitions(),
      skill::events::Definitions(),
      pty::events::Definitions(),
      persistent_pty::events::Definitions(),
      shell::events::Definitions(),
      job::events::Definitions(),
      form::events::Definitions(),
      websearch::events::Definitions(),
      push::events::Definitions(),
      artifact::events::Definitions(),
      session_asset::events::Definitions()
  );
  return definitions;
}

}  // namespace

const std::vector<event::Definition> &ServerDefinitions() {
  static const std::vector<event::Definition> definitions = [] {
    DefinitionsList out = join(
        foundationDefinitions(),
        featureDefinitions(),
        session_status_event::events::Definitions(),
        tui_event::events::Definitions(),
        installation_event::events::Definitions(),
        vcs_event::events::Definitions()
    );
    out.push_back(mcp_event::events::StatusChanged());
    out.push_back(mcp_event::events::ResourcesChanged());
    out.push_back(mcp_event::events::ExperimentalEvent());
    return event::inventory(std::move(out));
  }();
  return definitions;
}

const std::map<std::string, event::Definition> &Server() {
  static const std::map<std::string, event::Definition> latest = event::latest(ServerDefinitions());
  return latest;
}

bool isServer(std::string_view type) { return Server().contains(std::string(type)); }

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = join(
      foundationDefinitions(),
      installation_event::events::Definitions(),
      featureDefinitions(),
      lsp_event::events::Definitions(),
      tui_event::events::Definitions(),
      mcp_event::events::Definitions(),
      legacy_event_v1::Definitions(),
      filesystem_v1::events::Definitions(),
      session_status_event::events::Definitions(),
      vcs_event::events::Definitions(),
      workspace_event::events::Definitions(),
      worktree_event::events::Definitions(),
      server_event::events::Definitions()
  );
  return definitions;
}

const std::map<std::string, event::Definition> &Latest() {
  static const std::map<std::string, event::Definition> latest = event::latest(Definitions());
  return latest;
}

}  // namespace lazycode::schema::event_manifest
