#include "ai/generation.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <variant>

#include "util/duration.hpp"

namespace lazycode::ai::generation {
namespace {

std::optional<util::Duration> parseTime(const Time &value) {
  if (const auto *millis = std::get_if<std::chrono::milliseconds>(&value)) return util::Duration(*millis);
  const auto parsed = util::parseDuration(std::get<std::string>(value));
  if (!parsed) return std::nullopt;
  return util::Duration(*parsed);
}

std::string describeTime(const Time &value) {
  if (const auto *millis = std::get_if<std::chrono::milliseconds>(&value)) return std::to_string(millis->count());
  return std::get<std::string>(value);
}

}  // namespace

Status Status::running() {
  Status status;
  status.status = State::running;
  return status;
}

Status Status::running(double progress) {
  Status status;
  status.status = State::running;
  status.progress = progress;
  return status;
}

Status Status::completed() {
  Status status;
  status.status = State::completed;
  return status;
}

Status Status::failed(schema::AIError error) {
  Status status;
  status.status = State::failed;
  status.error = std::move(error);
  return status;
}

Status Status::cancelled() {
  Status status;
  status.status = State::cancelled;
  return status;
}

Status Status::expired() {
  Status status;
  status.status = State::expired;
  return status;
}

schema::AIError timeoutError(const std::string &id, util::Duration timeout) {
  schema::Timeout reason;
  reason.message = "Generation " + id + " did not finish within " + util::duration(timeout.count());
  reason.scope = schema::TimeoutScope::poll;
  const double millis = std::ceil(timeout.count());
  reason.timeoutMs = static_cast<std::uint32_t>(
      std::min<double>(std::numeric_limits<std::uint32_t>::max(), std::max(0.0, millis)));
  return schema::AIError{schema::AIErrorReason{reason}, std::nullopt};
}

lazycode::Result<Polling, schema::AIError> polling(const std::optional<AwaitOptions> &options) {
  using Outcome = lazycode::Result<Polling, schema::AIError>;
  Polling parsed;
  if (!options || !options->poll) return Outcome::ok(parsed);
  const auto parse = [](const char *name, const std::optional<Time> &value,
                        util::Duration &target) -> std::optional<schema::AIError> {
    if (!value) return std::nullopt;
    const auto duration = parseTime(*value);
    if (!duration) {
      schema::InvalidRequest reason;
      reason.message = "poll." + std::string(name) + " is not a valid duration: " + describeTime(*value);
      return schema::AIError{schema::AIErrorReason{reason}, std::nullopt};
    }
    target = *duration;
    return std::nullopt;
  };
  if (auto error = parse("interval", options->poll->interval, parsed.interval)) {
    return Outcome::err(std::move(*error));
  }
  if (auto error = parse("timeout", options->poll->timeout, parsed.timeout)) {
    return Outcome::err(std::move(*error));
  }
  return Outcome::ok(parsed);
}

}  // namespace lazycode::ai::generation
