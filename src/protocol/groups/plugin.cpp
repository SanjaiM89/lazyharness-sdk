#include "protocol/groups/plugin.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makePluginGroup() {
  Group group{"server.plugin", "plugin", "Experimental plugin routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/plugin",
      .operationId = "plugin.list",
      .summary = "List plugins",
      .description = "Retrieve enabled server plugins and their current status.",
      .tags = {"plugin"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Array<Plugin.Info>>",
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/plugin/gui",
      .operationId = "plugin.gui",
      .summary = "Read plugin GUI manifest",
      .description = "Read an active plugin's Psychoscript `./gui-experimental` manifest descriptor "
                     "(`directory`, `manifest`, `revision`, and `options`). Pass `include=files` to also return "
                     "the folder's UTF-8 source and asset files for web and remote clients. Fails with not "
                     "found when no active plugin has the id or the plugin exports no supported "
                     "`./gui-experimental` manifest.",
      .tags = {"plugin"},
      .query = {locationQueryParameter(),
                QueryParameter{"id", "Plugin.ID", std::nullopt, false, std::nullopt},
                QueryParameter{"include", "\"files\"", std::nullopt, false, std::nullopt},
                QueryParameter{"revision", "string", std::nullopt, false, std::nullopt}},
      .success = "Location.Response<Plugin.GuiBundle>",
      .errors = {"PluginNotFoundError"},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/plugin/check",
      .operationId = "plugin.check",
      .summary = "Check plugin updates",
      .description = "Check one or all package plugins for available updates.",
      .tags = {"plugin"},
      .query = {locationQueryParameter()},
      .requestBody = "{ target?: string }",
      .success = "Location.Response<Array<Plugin.Info>>",
      .errors = {"InvalidRequestError"},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/plugin/update",
      .operationId = "plugin.update",
      .summary = "Update plugins",
      .description = "Update package plugins concurrently and notify active locations to reload them. "
                     "Responds once every update has finished; fails when any update fails.",
      .tags = {"plugin"},
      .query = {locationQueryParameter()},
      .requestBody = "{ targets: Array<string> }",
      .errors = {"InvalidRequestError", "ServiceUnavailableError"},
  });
  return group;
}

}  // namespace lazycode::protocol::groups
