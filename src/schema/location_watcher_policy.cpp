#include "schema/location_watcher_policy.hpp"

#include <algorithm>
#include <exception>

namespace lazycode::schema::location_watcher_policy {

void Policy::Editor::add(const std::vector<std::string> &ignore) {
  ignore_.insert(ignore_.end(), ignore.begin(), ignore.end());
}

const std::vector<std::string> &Policy::Editor::list() const { return ignore_; }

const std::vector<std::string> &Policy::current() {
  if (!dirty_) return value_;
  std::vector<std::string> next;
  Editor editor(next);
  for (const auto &entry : transforms_) entry->run(editor);
  value_ = std::move(next);
  dirty_ = false;
  return value_;
}

Policy::Registration Policy::transform(Transform update) {
  auto entry = std::make_shared<Entry>(Entry{nextId_++, std::move(update)});
  transforms_.push_back(entry);
  Registration registration;
  registration.dispose = [this, entry]() {
    const auto found = std::find(transforms_.begin(), transforms_.end(), entry);
    if (found == transforms_.end()) return;
    transforms_.erase(found);
    changed();
  };
  changed();
  return registration;
}

Policy::Registration Policy::observe(Listener listener) {
  const std::size_t id = nextId_++;
  listeners_.emplace_back(id, std::move(listener));
  Registration registration;
  registration.dispose = [this, id]() {
    listeners_.erase(std::remove_if(listeners_.begin(), listeners_.end(),
                                     [id](const auto &item) { return item.first == id; }),
                     listeners_.end());
  };
  return registration;
}

bool Policy::hasListener(std::size_t id) const {
  return std::any_of(listeners_.begin(), listeners_.end(), [id](const auto &item) { return item.first == id; });
}

void Policy::notify() {
  const auto snapshot = listeners_;
  for (const auto &[id, listener] : snapshot) {
    if (!hasListener(id)) continue;
    listener(current());
  }
}

void Policy::changed() {
  dirty_ = true;
  if (batchActive_) {
    pendingNotify_ = true;
    return;
  }
  notify();
}

void Policy::reload() { changed(); }

void Policy::finishBatch() {
  batchActive_ = false;
  const bool pending = pendingNotify_;
  pendingNotify_ = false;
  if (pending) notify();
}

void Policy::batch(const std::function<void()> &work) {
  if (batchActive_) {
    work();
    return;
  }
  batchActive_ = true;
  pendingNotify_ = false;
  try {
    work();
  } catch (...) {
    const std::exception_ptr failure = std::current_exception();
    try {
      finishBatch();
    } catch (...) {
    }
    std::rethrow_exception(failure);
  }
  finishBatch();
}

}  // namespace lazycode::schema::location_watcher_policy
