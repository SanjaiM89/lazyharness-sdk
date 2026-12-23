#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>

#include "ai/api.hpp"
#include "ai/route/endpoint.hpp"
#include "ai/route/framing.hpp"
#include "ai/route/protocol.hpp"
#include "ai/route/request.hpp"
#include "ai/route/transport/http.hpp"
#include "ai/route/transport/index.hpp"
#include "ai/schema/options.hpp"
#include "schema/codec.hpp"

// The protocol and transport behind a built-in language API, and the factory
// that builds one.
namespace lazycode::ai::route {

using WireJson = lazycode::schema::Json;
using LanguageProtocol = protocol::Protocol<WireJson, std::string, WireJson, WireJson, Request>;
using LanguageTransport = transport::Transport<transport::HttpPrepared<std::string>, std::string>;

}  // namespace lazycode::ai::route

namespace lazycode::ai::api {

// The wire behind a language API: how a request becomes a body and how the
// response stream decodes, plus its path and wire headers.
struct LanguageWire {
  lazycode::ai::route::LanguageProtocol protocol;
  lazycode::ai::route::LanguageTransport transport;
  lazycode::ai::route::endpoint::EndpointPart<lazycode::ai::route::WireJson, lazycode::ai::route::Request> path;
  std::optional<std::function<std::map<std::string, std::string>(const lazycode::ai::route::Request &)>> headers;
};

}  // namespace lazycode::ai::api

namespace lazycode::ai::route {

// What building a language API takes (api.ts's HttpInput): a transport, or a
// framing for the HTTP/JSON transport.
struct HttpInput {
  std::string name;
  LanguageProtocol protocol;
  endpoint::Definition<WireJson, Request> path;
  std::optional<std::function<std::map<std::string, std::string>(const Request &)>> headers;
  std::optional<api::ByModel<schema::Capabilities>> capabilities;
  std::optional<api::CompactionCapability> compact;
  std::optional<LanguageTransport> transport;
  std::optional<framing::Definition<std::string>> framing;
};

// The language API for `input`.
api::LanguageApi http(HttpInput input);

}  // namespace lazycode::ai::route
