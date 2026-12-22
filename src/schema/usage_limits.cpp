#include "schema/usage_limits.hpp"

namespace lazycode::schema {
namespace limits = usage_limits;

limits::Meter Codec<limits::Meter>::decode(const Json &value) {
  ObjectDecoder fields(value);
  limits::Meter out;
  out.percent = fields.required<double>("percent");
  if (out.percent < 0 || out.percent > 100) fields.fail("percent", "expected a percentage");
  out.limited = fields.required<bool>("limited");
  out.resetsAt = fields.required<double>("resetsAt");
  return out;
}

Json Codec<limits::Meter>::encode(const limits::Meter &value) {
  return Json{{"percent", value.percent}, {"limited", value.limited}, {"resetsAt", value.resetsAt}};
}

limits::Go Codec<limits::Go>::decode(const Json &value) {
  ObjectDecoder fields(value);
  limits::Go out;
  out.rolling = fields.required<limits::Meter>("rolling");
  out.weekly = fields.required<limits::Meter>("weekly");
  out.monthly = fields.required<limits::Meter>("monthly");
  return out;
}

Json Codec<limits::Go>::encode(const limits::Go &value) {
  Json out = Json::object();
  out["rolling"] = encodeValue(value.rolling);
  out["weekly"] = encodeValue(value.weekly);
  out["monthly"] = encodeValue(value.monthly);
  return out;
}

limits::BudgetModel Codec<limits::BudgetModel>::decode(const Json &value) {
  ObjectDecoder fields(value);
  limits::BudgetModel out;
  out.providerID = fields.required<std::string>("providerID");
  out.modelID = fields.required<std::string>("modelID");
  out.name = fields.required<std::string>("name");
  out.spent = fields.optional<money::USD>("spent");
  return out;
}

Json Codec<limits::BudgetModel>::encode(const limits::BudgetModel &value) {
  Json out = Json::object();
  out["providerID"] = value.providerID;
  out["modelID"] = value.modelID;
  out["name"] = value.name;
  put(out, "spent", value.spent);
  return out;
}

limits::Budget Codec<limits::Budget>::decode(const Json &value) {
  ObjectDecoder fields(value);
  limits::Budget out;
  out.id = fields.required<std::string>("id");
  out.limit = fields.required<money::USD>("limit");
  out.spent = fields.required<money::USD>("spent");
  const std::string scope = fields.required<std::string>("scope");
  if (scope == "combined") {
    out.combined = true;
  } else if (scope != "each") {
    fields.fail("scope", "unknown budget scope");
  }
  const std::string per = fields.required<std::string>("per");
  if (per == "model") {
    out.perModel = true;
  } else if (per != "set") {
    fields.fail("per", "unknown budget per");
  }
  const std::string coverage = fields.required<std::string>("coverage");
  if (coverage == "models") {
    out.modelsOnly = true;
  } else if (coverage != "all") {
    fields.fail("coverage", "unknown budget coverage");
  }
  out.models = fields.required<std::vector<limits::BudgetModel>>("models");
  out.vendors = fields.required<std::vector<std::string>>("vendors");
  out.inputPriceAtLeast = fields.optional<money::USDPerMillionTokens>("inputPriceAtLeast");
  out.picked = fields.required<bool>("picked");
  out.shared = fields.required<bool>("shared");
  out.resetsAt = fields.required<double>("resetsAt");
  return out;
}

Json Codec<limits::Budget>::encode(const limits::Budget &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["limit"] = value.limit;
  out["spent"] = value.spent;
  out["scope"] = value.combined ? "combined" : "each";
  out["per"] = value.perModel ? "model" : "set";
  out["coverage"] = value.modelsOnly ? "models" : "all";
  out["models"] = encodeValue(value.models);
  out["vendors"] = value.vendors;
  put(out, "inputPriceAtLeast", value.inputPriceAtLeast);
  out["picked"] = value.picked;
  out["shared"] = value.shared;
  out["resetsAt"] = value.resetsAt;
  return out;
}

limits::Info Codec<limits::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  limits::Info out;
  if (!fields.has("workspace")) fields.fail("workspace", "missing required property");
  const Json workspace = fields.value().at("workspace");
  ObjectDecoder workspaceFields(workspace);
  out.workspace.id = workspaceFields.required<std::string>("id");
  out.workspace.name = workspaceFields.optional<std::string>("name");
  out.workspace.usageURL = workspaceFields.required<std::string>("usageURL");
  out.go = fields.optional<limits::Go>("go");
  out.budgets = fields.required<std::vector<limits::Budget>>("budgets");
  return out;
}

Json Codec<limits::Info>::encode(const limits::Info &value) {
  Json out = Json::object();
  Json workspace = Json{{"id", value.workspace.id}};
  put(workspace, "name", value.workspace.name);
  workspace["usageURL"] = value.workspace.usageURL;
  out["workspace"] = std::move(workspace);
  put(out, "go", value.go);
  out["budgets"] = encodeValue(value.budgets);
  return out;
}

}  // namespace lazycode::schema
