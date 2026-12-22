#include "schema/session_stats.hpp"

namespace lazycode::schema::session_stats {

std::string_view toString(ToolMode value) {
  switch (value) {
    case ToolMode::none: return "none";
    case ToolMode::summary: return "summary";
    case ToolMode::detail: return "detail";
  }
  return "none";
}

std::optional<ToolMode> toolModeFromString(std::string_view value) {
  if (value == "none") return ToolMode::none;
  if (value == "summary") return ToolMode::summary;
  if (value == "detail") return ToolMode::detail;
  return std::nullopt;
}

}  // namespace lazycode::schema::session_stats

namespace lazycode::schema {
namespace stats = session_stats;

namespace {

stats::ToolTotals decodeTotals(const Json &value) {
  ObjectDecoder fields(value);
  stats::ToolTotals out;
  out.calls = fields.required<int64_t>("calls");
  out.succeeded = fields.required<int64_t>("succeeded");
  out.failed = fields.required<int64_t>("failed");
  out.unfinished = fields.required<int64_t>("unfinished");
  return out;
}

Json encodeTotals(const stats::ToolTotals &value) {
  return Json{{"calls", value.calls},
              {"succeeded", value.succeeded},
              {"failed", value.failed},
              {"unfinished", value.unfinished}};
}

Json encodeUsage(const stats::ToolUsage &value) {
  Json out = Json::object();
  out["name"] = value.name;
  out["calls"] = value.calls;
  out["succeeded"] = value.succeeded;
  out["failed"] = value.failed;
  out["unfinished"] = value.unfinished;
  put(out, "durationP50", value.durationP50);
  return out;
}

}  // namespace

stats::Tools Codec<stats::Tools>::decode(const Json &value) {
  ObjectDecoder fields(value);
  stats::Tools out;
  out.mode = fields.required<stats::ToolMode>("mode");
  if (out.mode == stats::ToolMode::none) return out;
  if (!fields.value().contains("totals")) fields.fail("totals", "missing required property");
  out.totals = decodeTotals(fields.value().at("totals"));
  if (out.mode == stats::ToolMode::detail) {
    if (!fields.has("usage")) fields.fail("usage", "missing required property");
    for (const Json &item : fields.value().at("usage")) {
      ObjectDecoder usageFields(item);
      stats::ToolUsage usage;
      usage.name = usageFields.required<std::string>("name");
      usage.calls = usageFields.required<int64_t>("calls");
      usage.succeeded = usageFields.required<int64_t>("succeeded");
      usage.failed = usageFields.required<int64_t>("failed");
      usage.unfinished = usageFields.required<int64_t>("unfinished");
      usage.durationP50 = usageFields.optional<double>("durationP50");
      out.usage.push_back(std::move(usage));
    }
  }
  return out;
}

Json Codec<stats::Tools>::encode(const stats::Tools &value) {
  Json out = Json::object();
  out["mode"] = stats::toString(value.mode);
  if (value.mode == stats::ToolMode::none) return out;
  out["totals"] = encodeTotals(value.totals.value_or(stats::ToolTotals{}));
  if (value.mode == stats::ToolMode::detail) {
    Json usage = Json::array();
    for (const auto &item : value.usage) usage.push_back(encodeUsage(item));
    out["usage"] = std::move(usage);
  }
  return out;
}

stats::Info Codec<stats::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  stats::Info out;
  if (!fields.has("range")) fields.fail("range", "missing required property");
  const Json range = fields.value().at("range");
  ObjectDecoder rangeFields(range);
  out.range.from = rangeFields.required<double>("from");
  out.range.to = rangeFields.required<double>("to");
  out.sessions = fields.required<int64_t>("sessions");
  out.subagents = fields.required<int64_t>("subagents");
  out.prompts = fields.required<int64_t>("prompts");
  out.steps = fields.required<int64_t>("steps");
  out.tokens = fields.required<token_usage::Info>("tokens");
  out.cost = fields.required<money::USD>("cost");
  out.tools = fields.required<stats::Tools>("tools");
  out.activeDays = fields.required<int64_t>("activeDays");
  out.streak = fields.required<int64_t>("streak");
  if (!fields.has("activity")) fields.fail("activity", "missing required property");
  for (const Json &item : fields.value().at("activity")) {
    ObjectDecoder activityFields(item);
    stats::Activity activity;
    activity.date = activityFields.required<std::string>("date");
    activity.steps = activityFields.required<int64_t>("steps");
    out.activity.push_back(std::move(activity));
  }
  if (!fields.has("models")) fields.fail("models", "missing required property");
  for (const Json &item : fields.value().at("models")) {
    ObjectDecoder modelFields(item);
    stats::ModelUsage usage;
    usage.model = modelFields.required<model::Ref>("model");
    usage.steps = modelFields.required<int64_t>("steps");
    usage.tokens = modelFields.required<token_usage::Info>("tokens");
    usage.cost = modelFields.required<money::USD>("cost");
    out.models.push_back(std::move(usage));
  }
  return out;
}

Json Codec<stats::Info>::encode(const stats::Info &value) {
  Json out = Json::object();
  out["range"] = Json{{"from", value.range.from}, {"to", value.range.to}};
  out["sessions"] = value.sessions;
  out["subagents"] = value.subagents;
  out["prompts"] = value.prompts;
  out["steps"] = value.steps;
  out["tokens"] = encodeValue(value.tokens);
  out["cost"] = value.cost;
  out["tools"] = encodeValue(value.tools);
  out["activeDays"] = value.activeDays;
  out["streak"] = value.streak;
  Json activity = Json::array();
  for (const auto &item : value.activity) activity.push_back(Json{{"date", item.date}, {"steps", item.steps}});
  out["activity"] = std::move(activity);
  Json models = Json::array();
  for (const auto &item : value.models) {
    models.push_back(Json{{"model", encodeValue(item.model)},
                          {"steps", item.steps},
                          {"tokens", encodeValue(item.tokens)},
                          {"cost", item.cost}});
  }
  out["models"] = std::move(models);
  return out;
}

stats::ToolMode Codec<stats::ToolMode>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = stats::toolModeFromString(text);
  if (!parsed) detail::mismatch("a tool mode", value);
  return *parsed;
}

Json Codec<stats::ToolMode>::encode(stats::ToolMode value) { return std::string(stats::toString(value)); }

}  // namespace lazycode::schema
