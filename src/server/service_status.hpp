#pragma once

#include <mutex>

namespace lazycode::server::service_status {

enum class StateType { starting, ready, stopping, failed };

// The server's lifecycle state. A startup failure is kept until shutdown, and
// stopping is sticky.
class ServiceStatus {
 public:
  explicit ServiceStatus(StateType initial = StateType::starting);

  StateType current() const;
  void ready();
  void fail();
  void beginStopping();

 private:
  mutable std::mutex mutex_;
  StateType state_;
};

}  // namespace lazycode::server::service_status
