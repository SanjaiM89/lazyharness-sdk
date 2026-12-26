#include "schema/location_binding.hpp"

namespace lazycode::schema::location_binding {

Interface bind(const location::Ref &ref, const Services &services) {
  const bool local = !ref.workspaceID.has_value() && services.hostAvailable;
  const bool persist =
      ref.workspaceID.has_value() || (local && services.isDir && services.isDir(ref.directory));
  const Resolved resolved =
      services.resolve ? services.resolve(ref.directory, persist, local) : Resolved{};
  Interface out;
  out.directory = ref.directory;
  out.workspaceID = ref.workspaceID;
  out.project = location::ProjectRef{resolved.id, resolved.directory, resolved.canonical};
  out.vcs = resolved.vcs;
  return out;
}

}  // namespace lazycode::schema::location_binding
