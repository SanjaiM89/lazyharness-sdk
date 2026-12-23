#include "protocol/api.hpp"

#include <string>
#include <utility>
#include <vector>

#include "protocol/errors.hpp"

namespace lazycode::protocol {

namespace {

std::string responseSchema(const std::string &identifier) {
  return "#/components/schemas/" + identifier;
}

Json errorResponse(const std::string &tag) {
  Json content = Json{{"application/json", Json{{"schema", Json{{"$ref", responseSchema(tag + "Encoded")}}}}}};
  return Json{{"description", tag}, {"content", std::move(content)}};
}

}  // namespace

std::string_view toString(Method method) {
  switch (method) {
    case Method::get: return "GET";
    case Method::post: return "POST";
    case Method::put: return "PUT";
    case Method::patch: return "PATCH";
    case Method::delete_: return "DELETE";
    case Method::head: return "HEAD";
    case Method::options: return "OPTIONS";
  }
  return "GET";
}

std::string_view openApiName(Method method) {
  switch (method) {
    case Method::get: return "get";
    case Method::post: return "post";
    case Method::put: return "put";
    case Method::patch: return "patch";
    case Method::delete_: return "delete";
    case Method::head: return "head";
    case Method::options: return "options";
  }
  return "get";
}

std::string openApiPath(const std::string &path) {
  std::string out;
  out.reserve(path.size() + 8);
  for (size_t index = 0; index < path.size(); index++) {
    if (path[index] != ':') {
      out.push_back(path[index]);
      continue;
    }
    size_t end = index + 1;
    while (end < path.size() && path[end] != '/') end++;
    out += "{" + path.substr(index + 1, end - index - 1) + "}";
    index = end - 1;
  }
  return out;
}

void Api::add(Group group) { groups_.push_back(std::move(group)); }

std::vector<Route> Api::routes() const {
  std::vector<Route> out;
  for (const Group &group : groups_) {
    for (const Route &route : group.routes) out.push_back(route);
  }
  return out;
}

Json Api::toOpenApi() const {
  Json paths = Json::object();
  for (const Group &group : groups_) {
    for (const Route &route : group.routes) {
      Json operation = Json::object();
      operation["operationId"] = route.operationId;
      if (!route.summary.empty()) operation["summary"] = route.summary;
      if (!route.description.empty()) operation["description"] = route.description;
      operation["tags"] = route.tags;
      Json parameters = Json::array();
      for (const PathParameter &param : route.params) {
        parameters.push_back(Json{{"name", param.name},
                                  {"in", "path"},
                                  {"required", true},
                                  {"schema", Json{{"$ref", responseSchema(param.schema)}}}});
      }
      for (const QueryParameter &query : route.query) {
        Json parameter = Json{{"name", query.name}, {"in", "query"}, {"schema", Json{{"$ref", responseSchema(query.schema)}}}};
        if (query.style) parameter["style"] = *query.style;
        if (query.explode) parameter["explode"] = true;
        if (query.description) parameter["description"] = *query.description;
        parameters.push_back(std::move(parameter));
      }
      if (!parameters.empty()) operation["parameters"] = std::move(parameters);
      if (route.requestBody) {
        Json content =
            Json{{"application/json", Json{{"schema", Json{{"$ref", responseSchema(*route.requestBody)}}}}}};
        operation["requestBody"] = Json{{"content", std::move(content)}};
      }
      Json responses = Json::object();
      if (route.success) {
        Json content = Json{
            {route.successContentType, Json{{"schema", Json{{"$ref", responseSchema(*route.success)}}}}}};
        responses["200"] = Json{{"description", "Success"}, {"content", std::move(content)}};
      } else {
        responses["204"] = Json{{"description", "No content"}};
      }
      for (const std::string &error : route.errors) {
        const std::optional<int> status = httpStatusOf(error);
        if (!status) continue;
        const std::string key = std::to_string(*status);
        if (responses.contains(key)) continue;
        responses[key] = errorResponse(error);
      }
      operation["responses"] = std::move(responses);
      for (auto &[key, extension] : route.extensions.items()) operation[key] = extension;
      paths[openApiPath(route.path)][std::string(openApiName(route.method))] = std::move(operation);
    }
  }
  return Json{
      {"openapi", "3.1.0"},
      {"info", Json{{"title", "opencode HttpApi"}, {"version", "0.0.1"}}},
      {"paths", std::move(paths)},
  };
}

}  // namespace lazycode::protocol
