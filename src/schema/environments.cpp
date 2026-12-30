#include "schema/environments.hpp"

#include <memory>
#include <string>
#include <utility>
#include <variant>

#include "schema/environment_index.hpp"
#include "schema/workspace_id.hpp"

namespace lazycode::schema::environments {

namespace {

bool isWorkspace(const std::string &id) { return workspace_id::isValid(id); }

std::string describeError(const Json &error) {
  if (error.is_object()) {
    const auto tag = error.find("_tag");
    if (tag != error.end() && tag->is_string() && tag->get<std::string>() == "Machines.NotFound") {
      const auto machine = error.find("machine");
      if (machine != error.end() && machine->is_string()) {
        return environment_path::NotFound{machine->get<std::string>()}.message();
      }
    }
    const auto message = error.find("message");
    if (message != error.end() && message->is_string()) return message->get<std::string>();
  }
  return error.dump();
}

}  // namespace

environment::Interface local(const Source &source) {
  return source.hostAvailable ? environment::local(source.spawner) : environment::bare(source.spawner);
}

environment::Interface sandbox(const Source &source, const std::string &workspaceID) {
  environment::Driver driver = source.connectWorkspace ? source.connectWorkspace(workspaceID) : environment::Driver{};
  return environment::workspace(workspaceID, std::move(driver));
}

environment::Interface get(const Source &source, const std::string &id) {
  if (id == environment::localID()) return local(source);
  if (isWorkspace(id)) return sandbox(source, id);
  if (!source.machineGet) {
    const environment_path::NotFound missing{id};
    return environment::unavailable(id, Json{{"_tag", "Machines.NotFound"}, {"machine", id}}, missing.message());
  }
  auto machine = source.machineGet(id);
  if (machine) return std::move(machine).value();
  const auto &missing = machine.error();
  Json cause;
  cause["_tag"] = "Machines.NotFound";
  cause["machine"] = missing.machine;
  return environment::unavailable(id, cause, missing.message());
}

Result<environment::Interface, LookupError> lookup(const Source &source, const std::string &id) {
  if (id == environment::localID()) return Result<environment::Interface, LookupError>::ok(local(source));
  if (isWorkspace(id)) {
    const bool exists = source.workspaceExists && source.workspaceExists(id);
    if (!exists) return Result<environment::Interface, LookupError>::err(workspace::NotFound{id});
    return Result<environment::Interface, LookupError>::ok(sandbox(source, id));
  }
  if (!source.machineGet) {
    return Result<environment::Interface, LookupError>::err(environment_path::NotFound{id});
  }
  auto machine = source.machineGet(id);
  if (!machine) return Result<environment::Interface, LookupError>::err(machine.error());
  return Result<environment::Interface, LookupError>::ok(std::move(machine).value());
}

bool has(const Source &source, const std::string &id) {
  if (id == environment::localID()) return true;
  if (isWorkspace(id)) return source.workspaceExists && source.workspaceExists(id);
  if (!source.machineGet) return false;
  return static_cast<bool>(source.machineGet(id));
}

environment::Availability availability(const Source &source, const std::string &id) {
  if (id == environment::localID()) return environment::Availability{environment::Availability::Tag::ready, {}};
  if (isWorkspace(id)) {
    if (source.workspaceConnected && source.workspaceConnected(id)) {
      return environment::Availability{environment::Availability::Tag::ready, {}};
    }
    if (source.workspaceExists && source.workspaceExists(id)) {
      return environment::Availability{environment::Availability::Tag::cold, {}};
    }
    return environment::Availability{environment::Availability::Tag::unavailable,
                                     workspace::NotFound{id}.message()};
  }
  if (!source.machineReady) {
    return environment::Availability{environment::Availability::Tag::unavailable,
                                     environment_path::NotFound{id}.message()};
  }
  auto ready = source.machineReady(id);
  if (ready) return environment::Availability{environment::Availability::Tag::ready, {}};
  return environment::Availability{environment::Availability::Tag::unavailable, describeError(ready.error())};
}

}  // namespace lazycode::schema::environments
