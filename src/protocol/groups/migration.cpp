#include "protocol/groups/migration.hpp"

#include <string>
#include <type_traits>
#include <variant>

namespace lazycode::protocol::groups {

Group makeMigrationGroup() {
  Group group{"server.migration", "migration", "", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/migration/v1",
      .operationId = "experimental.migration.v1.status",
      .summary = "Get V1 migration status",
      .description = "Return the progress of the V1 to V2 session history migration.",
      .tags = {"migration"},
      .success = "V1MigrationStatus",
  });
  return group;
}

}  // namespace lazycode::protocol::groups

namespace lazycode::schema {

using lazycode::protocol::groups::V1MigrationProgress;
using lazycode::protocol::groups::V1MigrationStatus;

V1MigrationProgress Codec<V1MigrationProgress>::decode(const Json &value) {
  ObjectDecoder fields(value);
  V1MigrationProgress out;
  out.label = fields.required<std::string>("label");
  out.numerator = fields.optional<int>("numerator");
  out.denominator = fields.optional<int>("denominator");
  if (out.numerator && *out.numerator < 0) fields.fail("numerator", "expected a non-negative integer");
  if (out.denominator && *out.denominator < 0) fields.fail("denominator", "expected a non-negative integer");
  return out;
}

Json Codec<V1MigrationProgress>::encode(const V1MigrationProgress &value) {
  Json out = Json::object();
  out["label"] = value.label;
  put(out, "numerator", value.numerator);
  put(out, "denominator", value.denominator);
  return out;
}

V1MigrationStatus Codec<V1MigrationStatus>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string status = fields.required<std::string>("status");
  if (status == "required") return lazycode::protocol::groups::V1MigrationRequired{};
  if (status == "completed") return lazycode::protocol::groups::V1MigrationCompleted{};
  if (status == "running") {
    return lazycode::protocol::groups::V1MigrationRunning{
        fields.required<lazycode::protocol::groups::V1MigrationProgress>("progress")};
  }
  if (status == "error") {
    return lazycode::protocol::groups::V1MigrationFailed{fields.required<std::string>("error")};
  }
  fields.fail("status", "expected required, completed, running or error");
}

Json Codec<V1MigrationStatus>::encode(const V1MigrationStatus &value) {
  return std::visit(
      [](const auto &item) -> Json {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, lazycode::protocol::groups::V1MigrationRequired>) {
          return Json{{"status", "required"}};
        } else if constexpr (std::is_same_v<T, lazycode::protocol::groups::V1MigrationCompleted>) {
          return Json{{"status", "completed"}};
        } else if constexpr (std::is_same_v<T, lazycode::protocol::groups::V1MigrationRunning>) {
          return Json{{"status", "running"}, {"progress", encodeValue(item.progress)}};
        } else {
          return Json{{"status", "error"}, {"error", item.error}};
        }
      },
      value);
}

}  // namespace lazycode::schema
