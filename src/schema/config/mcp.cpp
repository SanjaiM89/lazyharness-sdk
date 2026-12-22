#include "schema/config/mcp.hpp"

namespace lazycode::schema {
namespace cfg_mcp = config::mcp;

cfg_mcp::Info Codec<cfg_mcp::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_mcp::Info out;
  out.timeout = fields.optional<mcp::TimeoutConfig>("timeout");
  out.servers = fields.optional<std::map<std::string, mcp::ServerConfig>>("servers");
  return out;
}

Json Codec<cfg_mcp::Info>::encode(const cfg_mcp::Info &value) {
  Json out = Json::object();
  put(out, "timeout", value.timeout);
  put(out, "servers", value.servers);
  return out;
}

}  // namespace lazycode::schema
