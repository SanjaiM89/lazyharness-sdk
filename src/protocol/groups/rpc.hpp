#pragma once

#include <optional>

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

// The payload of an RPC call; `input` is optionalKey.
struct RpcInput {
  std::optional<Json> input;

  bool operator==(const RpcInput &) const = default;
};

// The result of an RPC call; `output` is optionalKey.
struct RpcOutput {
  std::optional<Json> output;

  bool operator==(const RpcOutput &) const = default;
};

// server.rpc: plugin RPC routes.
Group makeRpcGroup();

}  // namespace lazycode::protocol::groups

namespace lazycode::schema {

template <>
struct Codec<lazycode::protocol::groups::RpcInput> {
  static lazycode::protocol::groups::RpcInput decode(const Json &value);
  static Json encode(const lazycode::protocol::groups::RpcInput &value);
};

template <>
struct Codec<lazycode::protocol::groups::RpcOutput> {
  static lazycode::protocol::groups::RpcOutput decode(const Json &value);
  static Json encode(const lazycode::protocol::groups::RpcOutput &value);
};

}  // namespace lazycode::schema
