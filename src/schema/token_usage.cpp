#include "schema/token_usage.hpp"

namespace lazycode::schema::token_usage {

double total(const Info &tokens) {
  return tokens.input + tokens.output + tokens.reasoning + tokens.cache.read + tokens.cache.write;
}

}  // namespace lazycode::schema::token_usage

namespace lazycode::schema {

token_usage::Info Codec<token_usage::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  token_usage::Info out;
  out.input = fields.required<double>("input");
  out.output = fields.required<double>("output");
  out.reasoning = fields.required<double>("reasoning");
  if (!fields.has("cache")) fields.fail("cache", "missing required property");
  const Json cache = fields.value().at("cache");
  ObjectDecoder cacheFields(cache);
  out.cache.read = cacheFields.required<double>("read");
  out.cache.write = cacheFields.required<double>("write");
  return out;
}

Json Codec<token_usage::Info>::encode(const token_usage::Info &value) {
  Json out = Json::object();
  out["input"] = value.input;
  out["output"] = value.output;
  out["reasoning"] = value.reasoning;
  out["cache"] = Json{{"read", value.cache.read}, {"write", value.cache.write}};
  return out;
}

}  // namespace lazycode::schema
