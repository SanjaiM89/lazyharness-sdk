#pragma once

#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "ai/route/protocol.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/options.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

// Wraps a language protocol that a gateway fronts: `prepare` supplies the
// gateway's providerOptions, and gateway metadata frames carry is collected
// and attached to the finish event's native metadata.
namespace lazycode::ai::protocols::utils::gateway_protocol {

using Json = lazycode::schema::Json;

// What `prepare` hands to the wrapped protocol: the request the inner body
// builder receives and gateway body fields appended after it.
template <class Request>
struct Prepared {
  Request request;
  Json body;
};

template <class Request>
struct Input {
  std::string id;
  std::function<asio::awaitable<lazycode::Result<Prepared<Request>, schema::AIError>>(const Request &)> prepare;
  // The `native` keys `prepare` reads.
  std::vector<std::string> nativeKeys;
};

// The wrapped protocol's parser state plus the gateway metadata merged from
// frames seen so far.
template <class State>
struct ParserState {
  State inner{};
  std::optional<Json> gateway;
};

// Reads `provider_metadata.gateway` from a GatewayHolder-shaped object,
// applying the upstream lenient decoders: a missing/malformed holder,
// `provider_metadata`, or `gateway` contributes nothing.
inline std::optional<Json> gatewayHolder(const Json &holder) {
  if (!holder.is_object()) return std::nullopt;
  const auto metadata = holder.find("provider_metadata");
  if (metadata == holder.end() || !metadata->is_object()) return std::nullopt;
  const auto gateway = metadata->find("gateway");
  if (gateway == metadata->end() || !gateway->is_object()) return std::nullopt;
  return std::optional<Json>(*gateway);
}

// The gateway metadata sources of one frame in merge order: the frame itself,
// a nested `response`, then each `choices[].delta`. A malformed `choices`
// value drops the whole choices list (lenient array decoding), matching the
// upstream schema.
inline std::vector<std::optional<Json>> gatewaySources(const Json &event) {
  std::vector<std::optional<Json>> sources;
  if (!event.is_object()) return sources;

  sources.push_back(gatewayHolder(event));

  if (const auto response = event.find("response"); response != event.end() && response->is_object()) {
    sources.push_back(gatewayHolder(*response));
  }

  if (const auto choices = event.find("choices");
      choices != event.end() && choices->is_array()) {
    bool valid = true;
    std::vector<std::optional<Json>> fromChoices;
    for (const auto &choice : *choices) {
      if (!choice.is_object()) {
        valid = false;
        break;
      }
      if (const auto delta = choice.find("delta"); delta != choice.end() && delta->is_object()) {
        fromChoices.push_back(gatewayHolder(*delta));
      } else {
        fromChoices.push_back(std::nullopt);
      }
    }
    if (valid) sources.insert(sources.end(), fromChoices.begin(), fromChoices.end());
  }
  return sources;
}

// Adds `gateway` to every finish event's native metadata when the batch
// contains a finish event; other events pass through unchanged.
inline void attachGatewayMetadata(std::vector<schema::StreamEvent> &events, const std::optional<Json> &gateway) {
  if (!gateway) return;
  bool hasFinish = false;
  for (const auto &event : events) {
    if (std::holds_alternative<schema::Finish>(event)) {
      hasFinish = true;
      break;
    }
  }
  if (!hasFinish) return;
  for (auto &event : events) {
    if (auto *finish = std::get_if<schema::Finish>(&event)) {
      Json native = finish->native && finish->native->is_object() ? *finish->native : Json::object();
      native["gateway"] = *gateway;
      finish->native = std::move(native);
    }
  }
}

template <class Event, class State, class Request>
route::protocol::Protocol<Json, std::string, Event, ParserState<State>, Request>
gatewayProtocol(const route::protocol::Protocol<Json, std::string, Event, State, Request> &protocol,
                Input<Request> input) {
  static_assert(std::is_same_v<Event, Json>, "gatewayProtocol requires JSON events in the C++ port");
  using namespace route::protocol;
  using WrappedState = ParserState<State>;
  using StepEffect = Effect<std::pair<WrappedState, std::vector<schema::StreamEvent>>>;

  ExtendPatch<Json, std::string, Event, State, Request, Json, Event, WrappedState> patch;
  patch.id = std::move(input.id);
  patch.nativeKeys = std::move(input.nativeKeys);

  patch.from = [prepare = std::move(input.prepare)](
                   const Request &request,
                   const std::function<Effect<Json>(const Request &)> &base) -> Effect<Json> {
    using Outcome = lazycode::Result<Json, schema::AIError>;
    auto prepared = co_await prepare(request);
    if (!prepared) co_return Outcome::err(prepared.error());
    auto body = co_await base(prepared.value().request);
    if (!body) co_return Outcome::err(body.error());
    // Upstream spreads both object bodies shallowly: prepared gateway fields
    // override the inner body at the top level.
    Json merged = body.value().is_object() ? body.value() : Json::object();
    if (prepared.value().body.is_object()) {
      for (const auto &[key, value] : prepared.value().body.items()) merged[key] = value;
    }
    co_return Outcome::ok(std::move(merged));
  };

  ProtocolStream<std::string, Event, WrappedState, Request> stream;
  stream.event = protocol.stream.event;
  stream.initial = [initial = protocol.stream.initial](const Request &request) {
    return WrappedState{initial(request), std::nullopt};
  };
  stream.step = [step = protocol.stream.step](WrappedState state, const Event &event) -> StepEffect {
    using Outcome = lazycode::Result<std::pair<WrappedState, std::vector<schema::StreamEvent>>, schema::AIError>;
    std::vector<std::optional<Json>> mergedItems;
    mergedItems.push_back(state.gateway);
    if constexpr (std::is_same_v<Event, Json>) {
      for (auto &source : gatewaySources(event)) mergedItems.push_back(std::move(source));
    }
    std::optional<Json> gateway = schema::mergeJsonRecords(mergedItems);
    auto outcome = co_await step(std::move(state.inner), event);
    if (!outcome) co_return Outcome::err(outcome.error());
    auto value = std::move(outcome).value();
    attachGatewayMetadata(value.second, gateway);
    co_return Outcome::ok(std::make_pair(WrappedState{std::move(value.first), std::move(gateway)},
                                         std::move(value.second)));
  };
  stream.terminal = protocol.stream.terminal;
  if (protocol.stream.onHalt) {
    auto onHalt = protocol.stream.onHalt;
    stream.onHalt = [onHalt = std::move(onHalt)](const WrappedState &state) -> Effect<std::vector<schema::StreamEvent>> {
      using Outcome = lazycode::Result<std::vector<schema::StreamEvent>, schema::AIError>;
      auto outcome = co_await onHalt(state.inner);
      if (!outcome) co_return Outcome::err(outcome.error());
      auto events = std::move(outcome).value();
      attachGatewayMetadata(events, state.gateway);
      co_return Outcome::ok(std::move(events));
    };
  }
  patch.stream = std::move(stream);
  return extend(protocol, patch);
}

}  // namespace lazycode::ai::protocols::utils::gateway_protocol
