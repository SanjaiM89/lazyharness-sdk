#include "schema/config/tool_output.hpp"

namespace lazycode::schema {
namespace cfg_tool_output = config::tool_output;

cfg_tool_output::Info Codec<cfg_tool_output::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_tool_output::Info out;
  out.max_lines = fields.optional<int64_t>("max_lines");
  if (out.max_lines && *out.max_lines <= 0) fields.fail("max_lines", "expected a positive integer");
  out.max_bytes = fields.optional<int64_t>("max_bytes");
  if (out.max_bytes && *out.max_bytes <= 0) fields.fail("max_bytes", "expected a positive integer");
  return out;
}

Json Codec<cfg_tool_output::Info>::encode(const cfg_tool_output::Info &value) {
  Json out = Json::object();
  put(out, "max_lines", value.max_lines);
  put(out, "max_bytes", value.max_bytes);
  return out;
}

}  // namespace lazycode::schema
