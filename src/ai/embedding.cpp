#include "ai/embedding.hpp"

#include <cmath>
#include <string>
#include <utility>

#include "ai/schema/options.hpp"

namespace lazycode::ai::embedding {

namespace {

schema::AIError invalidResult(const std::string &message) {
  schema::InvalidRequest reason;
  reason.message = message;
  return schema::AIError{schema::AIErrorReason{reason}, std::nullopt};
}

}  // namespace

Request request(const RequestInput &input) {
  Request out;
  out.model = input.model;
  out.native = input.native;
  out.http = input.http;
  out.apiKey = input.apiKey;
  out.dimensions = input.dimensions;
  out.inputType = input.inputType;
  out.values.reserve(input.values.size());
  for (const auto &value : input.values) {
    if (const auto *text = std::get_if<std::string>(&value)) {
      out.values.push_back(*text);
      continue;
    }
    auto made = media::make(value, std::nullopt);
    if (!made) throw made.error();
    out.values.push_back(std::move(made.value()));
  }
  return out;
}

Request request(const Request &input) { return input; }

lazycode::Result<Request, schema::AIError> parse(const Request &input) {
  using Outcome = lazycode::Result<Request, schema::AIError>;
  if (!model::isModel(input.model, Kind::embedding)) {
    return Outcome::err(invalidResult("Embedding requests need an embedding model"));
  }
  if (input.values.empty()) {
    return Outcome::err(invalidResult("Embedding values must not be empty"));
  }
  if (input.dimensions) {
    const double dimensions = *input.dimensions;
    if (!std::isfinite(dimensions) || dimensions <= 0 || dimensions != std::floor(dimensions)) {
      return Outcome::err(invalidResult("Embedding dimensions must be a positive integer"));
    }
  }
  if (input.inputType && *input.inputType != "query" && *input.inputType != "document") {
    return Outcome::err(invalidResult("Embedding inputType must be \"query\" or \"document\""));
  }
  if (input.native && !input.native->is_object()) {
    return Outcome::err(invalidResult("Embedding native options must be an object"));
  }
  if (input.http) {
    if (input.http->body && !input.http->body->is_object()) {
      return Outcome::err(invalidResult("http.body must be an object"));
    }
    if (input.http->timeout && !schema::parseTimeouts(input.http->timeout)) {
      return Outcome::err(invalidResult("http.timeout is not a valid timeout"));
    }
  }
  return Outcome::ok(input);
}

}  // namespace lazycode::ai::embedding
