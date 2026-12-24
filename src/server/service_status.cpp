#include "server/service_status.hpp"

namespace lazycode::server::service_status {

ServiceStatus::ServiceStatus(StateType initial) : state_(initial) {}

StateType ServiceStatus::current() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return state_;
}

void ServiceStatus::ready() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (state_ == StateType::starting) state_ = StateType::ready;
}

void ServiceStatus::fail() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (state_ == StateType::starting) state_ = StateType::failed;
}

void ServiceStatus::beginStopping() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (state_ != StateType::stopping) state_ = StateType::stopping;
}

}  // namespace lazycode::server::service_status
