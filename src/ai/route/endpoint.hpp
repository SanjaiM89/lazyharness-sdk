#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "ai/schema/errors.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

namespace lazycode::ai::route::endpoint {

using Json = lazycode::schema::Json;

// A parsed absolute URL with URLSearchParams-style query editing.
class URL {
 public:
  static std::optional<URL> parse(std::string_view value);

  void setSearchParam(const std::string &key, const std::string &value);
  void deleteSearchParam(const std::string &key);
  void appendSearchParam(const std::string &key, const std::string &value);
  [[nodiscard]] const std::vector<std::pair<std::string, std::string>> &searchParams() const { return query_; }
  [[nodiscard]] std::string toString() const;

  bool operator==(const URL &) const = default;

 private:
  std::string scheme_;
  std::string authority_;
  std::string path_;
  std::vector<std::pair<std::string, std::string>> query_;
};

// A base URL, or a thunk that builds one when a model is made (it reads the
// environment then and fails on settings that name no valid host).
using BaseURL = std::variant<std::string, std::function<lazycode::Result<std::string, schema::AIError>()>>;

// A query value: one parameter or repeated ones.
using QueryValues = std::variant<std::string, std::vector<std::string>>;

template <class Body, class Request>
struct EndpointInput {
  Request request;
  Body body;
};

template <class Body, class Request>
using EndpointPart = std::variant<std::string, std::function<std::string(const EndpointInput<Body, Request> &)>>;

// Declarative URL construction for one route.
template <class Body, class Request>
struct Definition {
  std::optional<BaseURL> baseURL;
  EndpointPart<Body, Request> path;
  std::map<std::string, QueryValues> query;
};

// A definition whose base URL is known; only these render.
template <class Body, class Request>
struct Resolved {
  std::optional<std::string> baseURL;
  EndpointPart<Body, Request> path;
  std::map<std::string, QueryValues> query;
};

// Construct an endpoint from a path string or path function.
template <class Body, class Request = Json>
Definition<Body, Request> path(EndpointPart<Body, Request> value, std::optional<BaseURL> baseURL = std::nullopt,
                               std::map<std::string, QueryValues> query = {}) {
  return Definition<Body, Request>{std::move(baseURL), std::move(value), std::move(query)};
}

template <class Body, class Request = Json>
Definition<Body, Request> path(std::string value, std::optional<BaseURL> baseURL = std::nullopt,
                               std::map<std::string, QueryValues> query = {}) {
  return path<Body, Request>(EndpointPart<Body, Request>(std::move(value)), std::move(baseURL), std::move(query));
}

// The error for a URL that does not parse.
inline schema::AIError invalidUrl(const std::string &value) {
  schema::InvalidRequest reason;
  reason.message = "Invalid request URL: " + value;
  return schema::AIError{reason, std::nullopt};
}

// Trim trailing slashes from a base URL.
std::string trimBaseUrl(std::string value);

template <class Body, class Request>
lazycode::Result<URL, schema::AIError> join(const std::optional<std::string> &baseURL, const std::string &path) {
  const std::string value = trimBaseUrl(baseURL.value_or("")) + path;
  const auto url = URL::parse(value);
  if (!url) return lazycode::Result<URL, schema::AIError>::err(invalidUrl(value));
  return lazycode::Result<URL, schema::AIError>::ok(*url);
}

// Overlay query parameters onto `url`; array values become repeated
// parameters.
inline URL applyQuery(URL url, const std::map<std::string, QueryValues> &query) {
  for (const auto &[key, value] : query) {
    if (const auto *single = std::get_if<std::string>(&value)) {
      url.setSearchParam(key, *single);
    } else {
      url.deleteSearchParam(key);
      for (const auto &item : std::get<std::vector<std::string>>(value)) url.appendSearchParam(key, item);
    }
  }
  return url;
}

template <class Body, class Request>
lazycode::Result<Resolved<Body, Request>, schema::AIError> resolve(const Definition<Body, Request> &endpoint) {
  using Outcome = lazycode::Result<Resolved<Body, Request>, schema::AIError>;
  Resolved<Body, Request> out;
  out.path = endpoint.path;
  out.query = endpoint.query;
  if (!endpoint.baseURL) return Outcome::ok(out);
  if (const auto *fixed = std::get_if<std::string>(&*endpoint.baseURL)) {
    out.baseURL = *fixed;
    return Outcome::ok(out);
  }
  const auto &deferred = std::get<std::function<lazycode::Result<std::string, schema::AIError>()>>(*endpoint.baseURL);
  auto built = deferred();
  if (!built) {
    schema::InvalidRequest reason;
    reason.message = built.error().message();
    return Outcome::err(schema::AIError{reason, std::nullopt});
  }
  out.baseURL = built.value();
  return Outcome::ok(out);
}

// The endpoint's URL for `input`.
template <class Body, class Request>
lazycode::Result<URL, schema::AIError> render(const Resolved<Body, Request> &endpoint,
                                              const EndpointInput<Body, Request> &input) {
  const std::string renderedPath = std::visit(
      [&](const auto &part) -> std::string {
        using T = std::decay_t<decltype(part)>;
        if constexpr (std::is_same_v<T, std::string>) return part;
        else return part(input);
      },
      endpoint.path);
  auto joined = join<Body, Request>(endpoint.baseURL, renderedPath);
  if (!joined) return joined;
  return lazycode::Result<URL, schema::AIError>::ok(applyQuery(joined.value(), endpoint.query));
}

}  // namespace lazycode::ai::route::endpoint
