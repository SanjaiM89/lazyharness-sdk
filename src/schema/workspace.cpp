#include "schema/workspace.hpp"

namespace lazycode::schema {

namespace wsp = workspace;

std::string wsp::NotFound::message() const { return "No workspace named " + Json(workspaceID).dump() + "."; }

wsp::DestroyResult Codec<wsp::DestroyResult>::decode(const Json &value) {
  ObjectDecoder fields(value);
  wsp::DestroyResult out;
  out.destroyed = fields.required<bool>("destroyed");
  return out;
}

Json Codec<wsp::DestroyResult>::encode(const wsp::DestroyResult &value) {
  return Json{{"destroyed", value.destroyed}};
}

wsp::Info Codec<wsp::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  wsp::Info out;
  out.id = fields.required<std::string>("id");
  if (!workspace_id::isValid(out.id)) fields.fail("id", "expected a wrk workspace id");
  out.provider = fields.required<std::string>("provider");
  out.binding = fields.required<wsp::Binding>("binding");
  out.createdAt = fields.required<double>("createdAt");
  out.lastUsedAt = fields.required<double>("lastUsedAt");
  return out;
}

Json Codec<wsp::Info>::encode(const wsp::Info &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["provider"] = value.provider;
  out["binding"] = value.binding;
  out["createdAt"] = value.createdAt;
  out["lastUsedAt"] = value.lastUsedAt;
  return out;
}

wsp::Error Codec<wsp::Error>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string tag = fields.required<std::string>("_tag");
  if (tag == "Workspace.NotFound") {
    wsp::NotFound out;
    out.workspaceID = fields.required<std::string>("workspaceID");
    return out;
  }
  if (tag == "Workspace.CreateConflict") {
    wsp::CreateConflict out;
    out.workspaceID = fields.required<std::string>("workspaceID");
    out.provider = fields.required<std::string>("provider");
    out.existingProvider = fields.required<std::string>("existingProvider");
    return out;
  }
  if (tag == "WorkspaceDriver.Error") {
    wsp::ProviderError out;
    out.message = fields.optional<std::string>("message");
    out.cause = fields.has("cause") ? std::optional<Json>(fields.value().at("cause")) : std::nullopt;
    return out;
  }
  if (tag == "WorkspaceDriver.ProviderNotFound") {
    wsp::ProviderNotFound out;
    out.provider = fields.required<std::string>("provider");
    return out;
  }
  fields.fail("_tag", "unknown workspace error");
}

Json Codec<wsp::Error>::encode(const wsp::Error &value) {
  Json out = Json::object();
  std::visit(
      [&out](const auto &error) {
        using T = std::decay_t<decltype(error)>;
        if constexpr (std::is_same_v<T, wsp::NotFound>) {
          out["_tag"] = "Workspace.NotFound";
          out["workspaceID"] = error.workspaceID;
        } else if constexpr (std::is_same_v<T, wsp::CreateConflict>) {
          out["_tag"] = "Workspace.CreateConflict";
          out["workspaceID"] = error.workspaceID;
          out["provider"] = error.provider;
          out["existingProvider"] = error.existingProvider;
        } else if constexpr (std::is_same_v<T, wsp::ProviderError>) {
          out["_tag"] = "WorkspaceDriver.Error";
          put(out, "message", error.message);
          if (error.cause) out["cause"] = *error.cause;
        } else {
          out["_tag"] = "WorkspaceDriver.ProviderNotFound";
          out["provider"] = error.provider;
        }
      },
      value);
  return out;
}

}  // namespace lazycode::schema
