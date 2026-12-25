#include "schema/plugin_update.hpp"

#include <exception>
#include <optional>
#include <utility>

namespace lazycode::schema::plugin_update {

namespace {
using Outcome = lazycode::Result<void, std::string>;
}  // namespace

Service::Service(Npm npm, ChangeListener onChange, IntervalListener onInterval, WarningListener onWarning)
    : npm_(std::move(npm)),
      onChange_(std::move(onChange)),
      onInterval_(std::move(onInterval)),
      onWarning_(std::move(onWarning)) {}

asio::awaitable<bool> Service::check(std::string target, bool refresh) {
  co_return co_await locks_.withLock(target, [this, target, refresh]() -> asio::awaitable<bool> {
    const std::int64_t checking = cycle_;
    std::optional<Status> previous;
    if (const auto found = status_.find(target); found != status_.end()) previous = found->second;
    if (!refresh && previous && previous->cycle == checking) co_return previous->outdated;

    bool value = previous ? previous->outdated : false;
    if (npm_.check) {
      try {
        const lazycode::Result<bool, std::string> result = co_await npm_.check(target);
        if (result.hasValue()) {
          value = result.value();
        } else if (onWarning_) {
          onWarning_(target, result.error());
        }
      } catch (const std::exception &error) {
        if (onWarning_) onWarning_(target, error.what());
      } catch (...) {
        if (onWarning_) onWarning_(target, "failed to check plugin update");
      }
    } else if (onWarning_) {
      onWarning_(target, "Npm.check is not supported in this runtime");
    }

    const bool before = previous ? previous->outdated : false;
    status_[target] = Status{value, checking};
    if (before != value && onChange_) onChange_(Change{target, value, false});
    co_return value;
  });
}

asio::awaitable<lazycode::Result<void, std::string>> Service::update(std::string target) {
  co_return co_await locks_.withLock(target, [this, target]() -> asio::awaitable<Outcome> {
    bool outdated = false;
    if (const auto found = status_.find(target); found != status_.end()) outdated = found->second.outdated;
    if (onChange_) onChange_(Change{target, outdated, true});

    Outcome outcome = Outcome::ok();
    if (npm_.update) {
      try {
        outcome = co_await npm_.update(target);
      } catch (const std::exception &error) {
        outcome = Outcome::err(error.what());
      } catch (...) {
        outcome = Outcome::err("failed to update plugin");
      }
    } else {
      outcome = Outcome::err("Npm.update is not supported in this runtime");
    }

    // Upstream clears the status in a tap before the onExit notification, so
    // the next check in this interval re-asks the registry after a success.
    const bool succeeded = outcome.hasValue();
    if (succeeded) status_.erase(target);
    if (onChange_) onChange_(Change{target, succeeded ? false : outdated, false});
    co_return outcome;
  });
}

std::int64_t Service::tick() {
  ++cycle_;
  if (onInterval_) onInterval_(cycle_);
  return cycle_;
}

}  // namespace lazycode::schema::plugin_update
