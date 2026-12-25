#pragma once

#include <optional>
#include <set>
#include <string>

#include "ai/api.hpp"
#include "ai/schema/options.hpp"
#include "schema/model.hpp"

namespace lazycode::ai::thinking_signature {

// The parts of SessionRunnerModel.Resolved that route learning keys on and
// that compatibility updates edit.
struct Resolved {
  lazycode::schema::model::Ref ref;
  struct Model {
    struct Api {
      std::optional<api::BaseURL> baseURL;
    } api;
    std::optional<::lazycode::ai::schema::LanguageModelCompatibility> compatibility;
  } model;
};

// Per-route memory of a thinking-block signature rejection. A route that
// rejected an empty signature requires signatures unless the model's
// compatibility already decides the field.
class Service {
 public:
  Resolved apply(const Resolved &resolved) const;

  // Records that this route rejected a thinking block sent back with an empty
  // signature.
  void reject(const Resolved &resolved);

 private:
  std::set<std::string> rejected_;
};

}  // namespace lazycode::ai::thinking_signature
