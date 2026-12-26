#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace lazycode::schema::wellknown_plugin {

inline constexpr const char *PLUGIN_ID = "opencode.wellknown";

struct Auth {
  std::vector<std::string> command;
  std::string env;

  bool operator==(const Auth &) const = default;
};

struct Entry {
  std::string origin;
  std::string integrationID;
  std::optional<Auth> auth;

  bool operator==(const Entry &) const = default;
};

// The integration fields this plugin writes. Upstream's editor.update passes
// the whole Integration.Info and sets its name.
struct Integration {
  std::string name;
};

struct Method {
  std::string id;
  std::string type;
  std::string label;
  std::vector<std::string> command;

  bool operator==(const Method &) const = default;
};

struct MethodUpdate {
  std::string integrationID;
  Method method;

  bool operator==(const MethodUpdate &) const = default;
};

struct Editor {
  std::function<void(const std::string &integrationID, const std::function<void(Integration &)> &update)> update;
  std::function<void(const MethodUpdate &update)> methodUpdate;
};

// `new URL(origin).hostname`: the authority host without port, lowercased.
// Throws std::invalid_argument when the origin has no scheme/authority.
std::string originHostname(const std::string &origin);

// Applies the wellknown snapshot to the integration editor. Every entry whose
// manifest declares auth names its integration after the origin hostname and
// inserts the "Log in" command method built from the manifest command. Entries
// without auth and the method-less rest of the manifest are skipped. Returns
// the integration IDs whose integrations were updated, in snapshot order.
std::vector<std::string> apply(const std::vector<Entry> &entries, Editor &editor);

}  // namespace lazycode::schema::wellknown_plugin
