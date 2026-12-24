#include "ai/providers/open_responses_options.hpp"

#include "schema/codec.hpp"

namespace lazycode::ai::providers::open_responses_options {

const schema::RequestOptions &statelessResponses() {
  static const schema::RequestOptions value = [] {
    schema::RequestOptions options;
    options.native = lazycode::schema::Json{
        {"store", false},
        {"include", lazycode::schema::Json::array({"reasoning.encrypted_content"})},
    };
    return options;
  }();
  return value;
}

}  // namespace lazycode::ai::providers::open_responses_options
