#pragma once

#include <string>
#include <variant>

#include "protocol/simulation.hpp"
#include "simulation/backend/network.hpp"
#include "util/stream.hpp"

// Driver-answered OpenAI chat endpoint for the simulated network: claims
// POST {DEFAULT_BASE_URL}{PATH}, invokes the simulated provider, and streams
// the driver's events back as an OpenAI Chat SSE response terminated by
// [DONE].
namespace lazycode::simulation::backend::openai {

using protocol::simulation::backend::FinishReason;
using protocol::simulation::backend::RawItem;
using protocol::simulation::backend::ReasoningDelta;
using protocol::simulation::backend::TextDelta;
using protocol::simulation::backend::ToolCallItem;
using protocol::simulation::backend::ToolInputDelta;
using protocol::simulation::backend::ToolInputStart;

inline constexpr std::string_view DEFAULT_BASE_URL = "https://api.openai.com/v1";
inline constexpr std::string_view PATH = "/chat/completions";

struct Finish {
  FinishReason reason = FinishReason::stop;

  bool operator==(const Finish &) const = default;
};

// One provider-neutral event, matching SimulationProtocol.Backend.Item plus
// the finish marker.
using ProviderResponseEvent =
    std::variant<TextDelta, ReasoningDelta, ToolInputStart, ToolInputDelta, ToolCallItem, RawItem, Finish>;

struct ProviderRequest {
  std::string url;
  schema::Json body;
};

struct ProviderDisconnectedError {
  std::string message;

  bool operator==(const ProviderDisconnectedError &) const = default;
};

using ProviderStream = util::Stream<ProviderResponseEvent, ProviderDisconnectedError>;
using Provider = std::function<ProviderStream(const ProviderRequest &)>;

// The simulated OpenAI route for one provider.
network::Route route(Provider provider);

}  // namespace lazycode::simulation::backend::openai
