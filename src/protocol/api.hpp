#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::protocol {

using Json = lazycode::schema::Json;

// HTTP verbs an endpoint can use.
enum class Method { get, post, put, patch, delete_, head, options };

// The wire name of a verb ("GET", "DELETE", ...).
std::string_view toString(Method method);

// The lowercase key of a verb in an OpenAPI path item ("get", "delete", ...).
std::string_view openApiName(Method method);

// A source path with `:name` segments as the OpenAPI `{name}` template.
std::string openApiPath(const std::string &path);

// One query parameter of a route.
struct QueryParameter {
  std::string name;
  // Identifier of the parameter's JSON Schema; the port has no schema
  // reflection, so the document names schemas instead of deriving them.
  std::string schema;
  std::optional<std::string> style;
  bool explode = false;
  std::optional<std::string> description;

  bool operator==(const QueryParameter &) const = default;
};

// One `:name` segment of a route's path.
struct PathParameter {
  std::string name;
  std::string schema;

  bool operator==(const PathParameter &) const = default;
};

// One endpoint of the API: where it lives and how it is documented. The typed
// request and response codecs belong to the schema package; this records
// their identifiers for the OpenAPI document and the server's route table.
struct Route {
  Method method = Method::get;
  std::string path;
  std::string operationId;
  std::string summary;
  std::string description;
  std::vector<std::string> tags;
  std::vector<PathParameter> params;
  std::vector<QueryParameter> query;
  // Schema identifiers of the request body, the success payload and every
  // error the route declares.
  std::optional<std::string> requestBody;
  std::optional<std::string> success;
  // The content type of the success payload; JSON unless a route serves
  // binary data.
  std::string successContentType = "application/json";
  std::vector<std::string> errors;
  // Extra operation members merged into the OpenAPI operation (x-websocket...).
  Json extensions = Json::object();
};

// A named group of routes, like an HttpApiGroup.
struct Group {
  std::string name;
  std::string title;
  std::string description;
  std::vector<Route> routes;
};

// The HTTP API: every registered group, and the OpenAPI document they
// describe.
class Api {
 public:
  void add(Group group);

  [[nodiscard]] const std::vector<Group> &groups() const { return groups_; }
  [[nodiscard]] std::vector<Route> routes() const;

  // The OpenAPI document for the registered routes: one path item per route,
  // with its operation id, summary, tags and declared response statuses.
  [[nodiscard]] Json toOpenApi() const;

 private:
  std::vector<Group> groups_;
};

}  // namespace lazycode::protocol
