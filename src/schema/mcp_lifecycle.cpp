#include "schema/mcp_lifecycle.hpp"

namespace lazycode::schema::mcp_lifecycle {
namespace {

template <class... Ts>
struct Overloaded : Ts... {
  using Ts::operator()...;
};
template <class... Ts>
Overloaded(Ts...) -> Overloaded<Ts...>;

}  // namespace

Phase next(const Phase &phase, const Transition &transition) {
  return std::visit(
      Overloaded{
          [&](const Connecting &connecting) -> Phase {
            // A server still starting keeps the startup window it began with.
            if (const auto *current = std::get_if<Starting>(&phase)) return *current;
            Starting out;
            out.started = connecting.started;
            out.settled = connecting.settled;
            out.retained = retained(phase);
            out.retry = retry(phase);
            return out;
          },
          [&](const Settled &) -> Phase {
            if (const auto *current = std::get_if<Starting>(&phase)) {
              return Idle{current->retained};
            }
            return phase;
          },
          [&](const Retain &transitionRetain) -> Phase {
            if (const auto *current = std::get_if<Starting>(&phase)) {
              Starting out = *current;
              out.retained = transitionRetain.retained;
              return out;
            }
            if (std::holds_alternative<Idle>(phase)) {
              return Idle{transitionRetain.retained};
            }
            if (const auto *failed = std::get_if<Failed>(&phase)) {
              if (transitionRetain.retained) return *failed;
              Failed out = *failed;
              out.retained.reset();
              return out;
            }
            if (const auto *auth = std::get_if<NeedsAuth>(&phase)) {
              if (transitionRetain.retained) return *auth;
              return NeedsAuth{auth->error, std::nullopt};
            }
            return phase;
          },
          [&](const Reset &reset) -> Phase { return Idle{reset.retained}; },
          [&](const Disabled &) -> Phase { return Disabled{}; },
          [&](const NeedsAuth &auth) -> Phase { return NeedsAuth{auth.error, auth.retained}; },
          [&](const Failed &failed) -> Phase { return Failed{failed.error, failed.retained, failed.retry}; },
      },
      transition);
}

void settle(const Phase &phase) {
  if (const auto *current = std::get_if<Starting>(&phase)) current->settled.openUnsafe();
}

std::optional<Starting> starting(const Phase &phase) {
  if (const auto *current = std::get_if<Starting>(&phase)) return *current;
  return std::nullopt;
}

bool disabled(const Phase &phase) { return std::holds_alternative<Disabled>(phase); }

bool needsAuth(const Phase &phase) { return std::holds_alternative<NeedsAuth>(phase); }

std::optional<Retained> retained(const Phase &phase) {
  if (const auto *current = std::get_if<Starting>(&phase)) return current->retained;
  if (const auto *current = std::get_if<Idle>(&phase)) return current->retained;
  if (const auto *current = std::get_if<NeedsAuth>(&phase)) return current->retained;
  if (const auto *current = std::get_if<Failed>(&phase)) return current->retained;
  return std::nullopt;
}

std::optional<mcp_resilience::Retry> retry(const Phase &phase) {
  if (const auto *current = std::get_if<Starting>(&phase)) return current->retry;
  if (const auto *current = std::get_if<Failed>(&phase)) return current->retry;
  return std::nullopt;
}

OfflineStatus offline(const Phase &phase) {
  if (std::holds_alternative<Starting>(phase) || std::holds_alternative<Idle>(phase)) {
    return OfflineStatus{"pending", std::nullopt};
  }
  if (std::holds_alternative<Disabled>(phase)) return OfflineStatus{"disabled", std::nullopt};
  if (const auto *auth = std::get_if<NeedsAuth>(&phase)) {
    return OfflineStatus{"needs_auth", auth->error};
  }
  const auto &failed = std::get<Failed>(phase);
  return OfflineStatus{"failed", failed.error};
}

std::string unavailable(const std::string &server, const Phase &phase) {
  if (const auto *failed = std::get_if<Failed>(&phase)) {
    if (failed->retry) {
      return "MCP server \"" + server + "\" lost its connection: " + failed->error +
             ". It reconnects on the next call; try again shortly.";
    }
    return "MCP server \"" + server + "\" is not connected: " + failed->error +
           ". Reconnect it from /mcps.";
  }
  if (const auto *auth = std::get_if<NeedsAuth>(&phase)) {
    return "MCP server \"" + server + "\" needs authentication: " + auth->error +
           ". Sign in from /mcps.";
  }
  if (std::holds_alternative<Disabled>(phase)) {
    return "MCP server \"" + server + "\" is disabled.";
  }
  return "MCP server \"" + server + "\" is not connected.";
}

}  // namespace lazycode::schema::mcp_lifecycle
