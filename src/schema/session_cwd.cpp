#include "schema/session_cwd.hpp"

#include "schema/environment_path.hpp"

namespace lazycode::schema::session_cwd {

Stored readStored(const std::optional<Metadata> &metadata) {
  if (!metadata) return {};
  const std::string key(METADATA_KEY);
  const auto found = metadata->find(key);
  if (found == metadata->end()) return Stored{std::nullopt, metadata};

  std::optional<environment::Place> cwd;
  if (const auto decoded = decode<environment::Place>(found->second); decoded) cwd = decoded.value();
  Metadata rest = *metadata;
  rest.erase(key);
  std::optional<Metadata> remaining;
  if (!rest.empty()) remaining = std::move(rest);
  return Stored{std::move(cwd), std::move(remaining)};
}

std::optional<Metadata> writeStored(const std::optional<Metadata> &metadata,
                                    const std::optional<environment::Place> &cwd) {
  const std::string key(METADATA_KEY);
  const bool hasStored = metadata && metadata->contains(key);
  if (!cwd && (!metadata || !hasStored)) return metadata;

  Metadata clean;
  if (metadata) {
    clean = *metadata;
    clean.erase(key);
  }
  if (cwd) clean[key] = encode(*cwd);
  if (clean.empty()) return std::nullopt;
  return clean;
}

std::string format(const Resolved &cwd, const std::string &path, const std::string &locationEnvironmentID) {
  if (cwd.environment.id == locationEnvironmentID) return path;
  return environment_path::format(cwd.environment.id, path);
}

Described describe(const Resolved &cwd, const std::string &locationEnvironmentID) {
  Described out;
  out.path = format(cwd, cwd.absolute, locationEnvironmentID);
  if (cwd.environment.id != locationEnvironmentID) out.machine = cwd.environment.id;
  return out;
}

}  // namespace lazycode::schema::session_cwd
