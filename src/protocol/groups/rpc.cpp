#include "protocol/groups/rpc.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makeRpcGroup() {
  Group group{"server.rpc", "rpc", "Plugin RPC routes.", {}};
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/rpc/:rpcID/:method",
      .operationId = "rpc.call",
      .summary = "Call a plugin RPC",
      .description = "Dispatch a method to the currently registered RPC at the requested location.",
      .tags = {"rpc"},
      .params = {{"rpcID", "std::string"}, {"method", "std::string"}},
      .query = {locationQueryParameter()},
      .requestBody = "Rpc.Input",
      .success = "Rpc.Output",
      .errors = {"RpcError", "RpcInternalError"},
  });
  return group;
}

}  // namespace lazycode::protocol::groups

namespace lazycode::schema {

using lazycode::protocol::groups::RpcInput;
using lazycode::protocol::groups::RpcOutput;

RpcInput Codec<RpcInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  RpcInput out;
  out.input = fields.optional<Json>("input");
  return out;
}

Json Codec<RpcInput>::encode(const RpcInput &value) {
  Json out = Json::object();
  put(out, "input", value.input);
  return out;
}

RpcOutput Codec<RpcOutput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  RpcOutput out;
  out.output = fields.optional<Json>("output");
  return out;
}

Json Codec<RpcOutput>::encode(const RpcOutput &value) {
  Json out = Json::object();
  put(out, "output", value.output);
  return out;
}

}  // namespace lazycode::schema
