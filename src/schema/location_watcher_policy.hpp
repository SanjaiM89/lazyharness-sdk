#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace lazycode::schema::location_watcher_policy {

// A synchronous policy store for watch-ignore patterns. Transformations are
// replayed in registration order; reads rebuild lazily after a change.
class Policy {
 public:
  struct Registration {
    std::function<void()> dispose;
  };

  class Editor {
   public:
    void add(const std::vector<std::string> &ignore);
    const std::vector<std::string> &list() const;

   private:
    friend class Policy;
    explicit Editor(std::vector<std::string> &ignore) : ignore_(ignore) {}
    std::vector<std::string> &ignore_;
  };

  using Transform = std::function<void(Editor &editor)>;
  using Listener = std::function<void(const std::vector<std::string> &ignore)>;

  Policy() = default;
  Policy(const Policy &) = delete;
  Policy &operator=(const Policy &) = delete;
  Policy(Policy &&) = delete;
  Policy &operator=(Policy &&) = delete;

  const std::vector<std::string> &current();
  Registration transform(Transform update);
  Registration observe(Listener listener);
  void reload();
  // Runs work as one notification batch. Nested batches join the active batch.
  void batch(const std::function<void()> &work);

 private:
  struct Entry {
    std::size_t id;
    Transform run;
  };

  void changed();
  void notify();
  void finishBatch();
  bool hasListener(std::size_t id) const;

  std::vector<std::shared_ptr<Entry>> transforms_;
  std::vector<std::pair<std::size_t, Listener>> listeners_;
  std::vector<std::string> value_;
  bool dirty_ = false;
  bool batchActive_ = false;
  bool pendingNotify_ = false;
  std::size_t nextId_ = 1;
};

}  // namespace lazycode::schema::location_watcher_policy
