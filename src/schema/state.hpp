#pragma once

#include <algorithm>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lazycode::schema::state {

// Thrown by synchronous test/runtime adapters to model Effect fiber
// interruption. Batches never roll back registrations when it escapes.
struct Interrupted : std::exception {
  [[nodiscard]] const char *what() const noexcept override { return "interrupted"; }
};

// Ordinary failures collected while a batch body and its deferred observers
// run. Mirrors Effect's aggregated Exit for the synchronous adapter.
struct BatchFailure : std::runtime_error {
  explicit BatchFailure(std::vector<std::string> messages)
      : std::runtime_error(join(messages)), failures(std::move(messages)) {}

  std::vector<std::string> failures;

 private:
  static std::string join(const std::vector<std::string> &messages) {
    std::string out;
    for (const auto &message : messages) {
      if (!out.empty()) out += "\n";
      out += message;
    }
    return out;
  }
};

struct Registration {
  std::function<void()> dispose;
};

struct Failure {
  std::string state;
  std::string cause;
};

struct GroupEntry {
  const void *owner = nullptr;
  std::function<bool()> remove;
  std::function<void()> notify;
  bool active = true;
};

struct Group {
  bool failed = false;
  std::function<void(const Failure &, std::function<void()>)> report;
  std::vector<std::shared_ptr<GroupEntry>> entries;
};

struct Grouped;

inline thread_local std::shared_ptr<Group> currentGroup;

struct Grouped {
  std::shared_ptr<Group> group;

  // Provides this group as CurrentGroup while `work` runs, matching the
  // upstream effect-wrapper returned by `State.group(report)`.
  template <class F>
  decltype(auto) operator()(F &&work) const {
    auto previous = currentGroup;
    currentGroup = group;
    struct Restore {
      std::shared_ptr<Group> previous;
      ~Restore() { currentGroup = std::move(previous); }
    } restore{std::move(previous)};
    return std::forward<F>(work)();
  }
};

// Groups registrations without coupling State to plugin identity or async
// cleanup. While `work` runs inside the returned wrapper, all transforms
// registered belong to one group. The first transform failure detaches the
// whole group and reports `{state, cause}` plus a refresh callback.
inline Grouped group(std::function<void(const Failure &, std::function<void()>)> report) {
  auto created = std::make_shared<Group>();
  created->report = std::move(report);
  return Grouped{std::move(created)};
}

struct Notification {
  const void *owner = nullptr;
  std::function<void()> run;
};

struct Batch {
  bool active = true;
  bool shutdown = false;
  std::vector<Notification> notifications;

  void add(const void *owner, std::function<void()> run) {
    for (const auto &existing : notifications) {
      if (existing.owner == owner) return;
    }
    notifications.push_back(Notification{owner, std::move(run)});
  }
};

inline thread_local std::shared_ptr<Batch> currentBatch;

inline void disableGroup(const std::shared_ptr<Group> &group, const Failure &failure) {
  if (!group || group->failed) return;
  group->failed = true;

  std::vector<Notification> notifications;
  const auto snapshot = group->entries;
  for (const auto &entry : snapshot) {
    if (!entry || !entry->active) continue;
    if (entry->remove) entry->remove();
    if (!entry->notify) continue;
    bool seen = false;
    for (const auto &existing : notifications) {
      if (existing.owner == entry->owner) {
        seen = true;
        break;
      }
    }
    if (!seen) notifications.push_back(Notification{entry->owner, entry->notify});
  }

  auto refresh = [notifications = std::move(notifications)]() mutable {
    for (auto &notification : notifications) notification.run();
  };
  if (group->report) group->report(failure, std::move(refresh));
}

inline std::string describeCurrentException() {
  try {
    throw;
  } catch (const std::exception &error) {
    return error.what();
  } catch (const char *error) {
    return error;
  } catch (...) {
    return "unknown";
  }
}

inline std::string describeException(const std::exception_ptr &error) {
  if (!error) return {};
  try {
    std::rethrow_exception(error);
  } catch (const std::exception &exception) {
    return exception.what();
  } catch (const char *message) {
    return message;
  } catch (...) {
    return "unknown";
  }
}

template <class F>
void runInBatch(bool shutdownFlag, F &&work) {
  auto previous = currentBatch;
  if (previous && previous->active && !shutdownFlag) {
    std::forward<F>(work)();
    return;
  }

  auto batchValue = std::make_shared<Batch>();
  batchValue->shutdown = shutdownFlag;
  currentBatch = batchValue;

  std::exception_ptr bodyError;
  bool bodyInterrupted = false;
  try {
    std::forward<F>(work)();
  } catch (const Interrupted &) {
    bodyInterrupted = true;
  } catch (...) {
    bodyError = std::current_exception();
  }

  batchValue->active = false;
  currentBatch = previous;

  if (bodyInterrupted) throw Interrupted();

  std::vector<std::string> failures;
  if (bodyError) failures.push_back(describeException(bodyError));

  bool observerInterrupted = false;
  for (auto &notification : batchValue->notifications) {
    try {
      notification.run();
    } catch (const Interrupted &) {
      observerInterrupted = true;
      break;
    } catch (const std::exception &error) {
      failures.push_back(error.what());
    } catch (const char *message) {
      failures.push_back(message);
    } catch (...) {
      failures.push_back("unknown");
    }
  }

  if (observerInterrupted) throw Interrupted();
  if (!failures.empty()) throw BatchFailure(std::move(failures));
}

// Coalesces notifications across all States until the work completes. Reads
// inside stay fresh and nothing is rolled back.
template <class F>
void batch(F &&work) {
  runInBatch(false, std::forward<F>(work));
}

// Runs work as shutdown: States changed inside it close permanently and never
// notify again.
template <class F>
void shutdown(F &&work) {
  runInBatch(true, std::forward<F>(work));
}

struct Inherited {
  std::shared_ptr<Batch> batch;

  template <class F>
  decltype(auto) operator()(F &&work) const {
    auto previous = currentBatch;
    currentBatch = batch;
    struct Restore {
      std::shared_ptr<Batch> previous;
      ~Restore() { currentBatch = std::move(previous); }
    } restore{std::move(previous)};
    return std::forward<F>(work)();
  }
};

// Captures the active batch (if any) for later execution. An escaped batch is
// inactive after its scope returns, so later changes notify immediately.
inline Inherited inherit() { return Inherited{currentBatch}; }

// Runs notify only when the serialized projection changes; the first
// notification always runs so a fresh Location announces an empty catalog.
template <class S>
std::function<void(const S &)> changes(std::function<std::string(const S &)> project,
                                       std::function<void(const S &)> notify) {
  auto published = std::make_shared<std::optional<std::string>>();
  return [published, project = std::move(project), notify = std::move(notify)](const S &value) {
    std::string next = project(value);
    if (published->has_value() && **published == next) return;
    *published = std::move(next);
    notify(value);
  };
}

// Result of a forked reconcile job. The synchronous adapter lets callers model
// the owning scope's closed state and a forked job's interrupt-only failure.
enum class ReconcileExit { success, failure, interrupted };

struct ReconcileResult {
  ReconcileExit kind = ReconcileExit::success;
  std::string cause;
};

inline void reconcile(bool rootClosed, const std::function<ReconcileResult(const std::function<void()> &)> &fork,
                      const std::function<void()> &work) {
  const ReconcileResult result = fork(work);
  if (result.kind == ReconcileExit::success) return;
  if (result.kind == ReconcileExit::interrupted) {
    if (rootClosed) return;
    throw Interrupted();
  }
  throw std::runtime_error(result.cause);
}

template <class S, class Editor>
class Interface {
 public:
  struct Options {
    std::optional<std::string> name;
    // Creates the empty base value for every rebuild.
    std::function<S()> initial;
    // Wraps mutable state in a domain-specific editor API.
    std::function<Editor(S &)> editor;
    // Observes the freshly rebuilt value outside the read path.
    std::function<void(const S &)> notify;
  };

  explicit Interface(Options options) : impl_(std::make_shared<Impl>(std::move(options))) {}
  Interface(const Interface &) = default;
  Interface &operator=(const Interface &) = default;
  Interface(Interface &&) = default;
  Interface &operator=(Interface &&) = default;

  // Rebuilds synchronously when transforms changed since the last read. Each
  // rebuild produces a new value; callers may retain earlier shared values.
  std::shared_ptr<const S> get() const { return impl_->get(); }

  // Marks a changed read-time dependency without scheduling a notification.
  void invalidate() const { impl_->invalidate(); }

  // Changes synchronously, including batched edits and grouped removals.
  std::uint64_t revision() const { return impl_->version; }

  Registration transform(std::function<void(Editor &)> update, Registration *out = nullptr) const {
    return impl_->transform(std::move(update), out);
  }

  // Invalidates and notifies like a registration would.
  void reload() const { impl_->changed(); }

 private:
  struct Entry {
    std::function<void(Editor &)> run;
    std::shared_ptr<Group> group;
    std::shared_ptr<GroupEntry> groupEntry;
    bool removed = false;
  };

  struct Impl : std::enable_shared_from_this<Impl> {
    explicit Impl(Options optionsValue) : options(std::move(optionsValue)) {
      value = std::make_shared<const S>(options.initial());
    }

    static bool removeEntry(const std::weak_ptr<Impl> &weakSelf, const std::weak_ptr<Entry> &weakEntry) {
      auto self = weakSelf.lock();
      auto entry = weakEntry.lock();
      if (!self || !entry || entry->removed) return false;
      entry->removed = true;
      if (entry->groupEntry) entry->groupEntry->active = false;
      if (entry->group && entry->groupEntry) {
        auto &entries = entry->group->entries;
        entries.erase(std::remove(entries.begin(), entries.end(), entry->groupEntry), entries.end());
      }
      self->dirty = true;
      ++self->version;
      return true;
    }

    void invalidate() {
      dirty = true;
      ++version;
    }

    std::shared_ptr<const S> get() {
      if (closed || !dirty) return value;
      while (true) {
        const std::uint64_t started = version;
        auto next = std::make_shared<S>(options.initial());
        Editor editor = options.editor(*next);

        transforms.erase(std::remove_if(transforms.begin(), transforms.end(),
                                        [](const std::shared_ptr<Entry> &entry) { return entry->removed; }),
                         transforms.end());

        for (std::size_t index = 0; index < transforms.size(); ++index) {
          auto transform = transforms[index];
          if (transform->removed) continue;
          try {
            transform->run(editor);
          } catch (const Interrupted &) {
            throw;
          } catch (...) {
            if (!transform->group) throw;
            const std::string cause = describeCurrentException();
            disableGroup(transform->group, Failure{options.name.value_or("anonymous"), cause});
          }
          // A nested read can disable a group that already contributed to
          // this candidate; restart from a fresh candidate.
          if (version != started) break;
        }

        if (version != started) continue;
        value = std::move(next);
        dirty = false;
        return value;
      }
    }

    void notifyNow() {
      if (closed) return;
      auto current = get();
      if (options.notify) options.notify(*current);
    }

    void changed() {
      if (closed) return;
      invalidate();
      auto current = currentBatch;
      if (current && current->active) {
        if (current->shutdown) {
          closed = true;
          return;
        }
        auto self = this->shared_from_this();
        current->add(this, [self]() { self->notifyNow(); });
        return;
      }
      notifyNow();
    }

    Registration transform(std::function<void(Editor &)> update, Registration *out) {
      auto self = this->shared_from_this();
      auto groupValue = currentGroup;
      if (groupValue && groupValue->failed) return Registration{[]() {}};

      auto entry = std::make_shared<Entry>();
      entry->run = std::move(update);
      entry->group = groupValue;

      std::weak_ptr<Impl> weakSelf = self;
      std::weak_ptr<Entry> weakEntry = entry;

      if (groupValue) {
        auto groupedEntry = std::make_shared<GroupEntry>();
        groupedEntry->owner = this;
        groupedEntry->remove = [weakSelf, weakEntry]() { return removeEntry(weakSelf, weakEntry); };
        groupedEntry->notify = [weakSelf]() {
          if (auto locked = weakSelf.lock()) locked->changed();
        };
        entry->groupEntry = groupedEntry;
        groupValue->entries.push_back(groupedEntry);
      }

      transforms.push_back(entry);
      Registration registration;
      registration.dispose = [self, weakSelf, weakEntry]() {
        if (removeEntry(weakSelf, weakEntry)) self->changed();
      };
      if (out) *out = registration;
      changed();
      return registration;
    }

    Options options;
    std::shared_ptr<const S> value;
    std::vector<std::shared_ptr<Entry>> transforms;
    std::uint64_t version = 0;
    bool dirty = false;
    bool closed = false;
  };

  std::shared_ptr<Impl> impl_;
};

template <class S, class Editor>
Interface<S, Editor> create(typename Interface<S, Editor>::Options options) {
  return Interface<S, Editor>(std::move(options));
}

}  // namespace lazycode::schema::state
