#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <random>
#include <set>
#include <utility>
#include <vector>

#include "schema/state.hpp"

using namespace lazycode::schema::state;

namespace {

struct Operation {
  int multiply = 1;
  int add = 0;
};

int applyOperation(int value, const Operation &operation) {
  return (value * operation.multiply + operation.add) % 10'007;
}

Operation randomOperation(std::mt19937 &rng) {
  static constexpr int multipliers[] = {-3, -2, 2, 3};
  return Operation{multipliers[rng() % 4], static_cast<int>(rng() % 19) - 9};
}

int randomSource(std::mt19937 &rng) { return static_cast<int>(rng() % 201) - 100; }

struct ReplayValue {
  int value = 0;
  std::vector<int> order;

  bool operator==(const ReplayValue &) const = default;
};

struct Command {
  enum class Type { append, read, dispose, reload };
  Type type = Type::read;
  int target = 0;
  int callback = 0;
  int registration = 0;
  int source = 0;
};

struct RegisteredEntry {
  Registration handle;
  int callback = 0;
  bool active = true;
};

}  // namespace

TEST_CASE("matches a full fold across reads, registrations, removals and batched reloads", "[state-replay]") {
  std::mt19937 rng(0x5EEDu);
  using ReplayState = Interface<ReplayValue, ReplayValue *>;

  for (int run = 0; run < 300; ++run) {
    std::array<int, 2> sources{randomSource(rng), randomSource(rng)};
    std::vector<Operation> operations;
    const int operationCount = 1 + static_cast<int>(rng() % 6);
    for (int index = 0; index < operationCount; ++index) operations.push_back(randomOperation(rng));

    std::vector<std::vector<Command>> batches;
    const int batchCount = 1 + static_cast<int>(rng() % 8);
    for (int batchIndex = 0; batchIndex < batchCount; ++batchIndex) {
      std::vector<Command> commands;
      const int commandCount = static_cast<int>(rng() % 49);
      for (int commandIndex = 0; commandIndex < commandCount; ++commandIndex) {
        Command command;
        const unsigned roll = rng() % 11;
        command.target = static_cast<int>(rng() % 2);
        if (roll < 4) {
          command.type = Command::Type::append;
          command.callback = static_cast<int>(rng() % 5);
        } else if (roll < 7) {
          command.type = Command::Type::read;
        } else if (roll < 9) {
          command.type = Command::Type::dispose;
          command.registration = static_cast<int>(rng() % 100);
        } else {
          command.type = Command::Type::reload;
          command.source = randomSource(rng);
        }
        commands.push_back(command);
      }
      batches.push_back(std::move(commands));
    }

    std::array<int, 2> notifications{0, 0};
    int calls = 0;
    std::vector<ReplayState> states;
    for (int index = 0; index < 2; ++index) {
      ReplayState::Options options;
      options.initial = [&sources, index] { return ReplayValue{sources[index], {}}; };
      options.editor = [](ReplayValue &value) { return &value; };
      options.notify = [&notifications, index](const ReplayValue &) { ++notifications[index]; };
      states.push_back(create<ReplayValue, ReplayValue *>(std::move(options)));
    }

    std::vector<std::function<void(ReplayValue *&)>> callbacks;
    for (std::size_t index = 0; index < operations.size(); ++index) {
      const Operation operation = operations[index];
      callbacks.push_back([&calls, operation, index](ReplayValue *&editor) {
        ++calls;
        editor->value = applyOperation(editor->value, operation);
        editor->order.push_back(static_cast<int>(index));
      });
    }

    std::array<std::vector<RegisteredEntry>, 2> registrations;
    auto expected = [&](int index) {
      std::vector<int> order;
      for (const auto &entry : registrations[static_cast<std::size_t>(index)]) {
        if (entry.active) order.push_back(entry.callback);
      }
      int value = sources[static_cast<std::size_t>(index)];
      for (int callback : order) value = applyOperation(value, operations[static_cast<std::size_t>(callback)]);
      return ReplayValue{value, order};
    };

    for (const auto &commands : batches) {
      const std::array<int, 2> before = notifications;
      std::array<bool, 2> dirty{false, false};
      batch([&] {
        for (const Command &command : commands) {
          const int target = command.target % 2;
          auto &state = states[static_cast<std::size_t>(target)];
          auto &entries = registrations[static_cast<std::size_t>(target)];
          switch (command.type) {
            case Command::Type::append: {
              const int callback = command.callback % static_cast<int>(callbacks.size());
              auto handle = state.transform(callbacks[static_cast<std::size_t>(callback)]);
              entries.push_back(RegisteredEntry{handle, callback, true});
              dirty[static_cast<std::size_t>(target)] = true;
              break;
            }
            case Command::Type::read: {
              const ReplayValue actual = *state.get();
              const ReplayValue wanted = expected(target);
              CHECK(actual == wanted);
              break;
            }
            case Command::Type::dispose: {
              if (entries.empty()) break;
              auto &entry = entries[static_cast<std::size_t>(command.registration) % entries.size()];
              entry.handle.dispose();
              if (!entry.active) break;
              entry.active = false;
              dirty[static_cast<std::size_t>(target)] = true;
              break;
            }
            case Command::Type::reload: {
              sources[static_cast<std::size_t>(target)] = command.source;
              state.reload();
              dirty[static_cast<std::size_t>(target)] = true;
              break;
            }
          }
        }
        CHECK(notifications == before);
      });
      for (int index = 0; index < 2; ++index) {
        CHECK(notifications[static_cast<std::size_t>(index)] ==
              before[static_cast<std::size_t>(index)] + (dirty[static_cast<std::size_t>(index)] ? 1 : 0));
      }
      const int flushed = calls;
      for (int index = 0; index < 2; ++index) {
        CHECK(*states[static_cast<std::size_t>(index)].get() == expected(index));
      }
      CHECK(calls == flushed);
    }
  }
}

TEST_CASE("rebuilds all active callbacks once per change, reads for free otherwise, and never touches retained values",
          "[state-replay]") {
  std::mt19937 rng(0xC0FFEEu);
  for (int run = 0; run < 300; ++run) {
    struct Chunk {
      std::vector<Operation> append;
      int reads = 1;
    };
    std::vector<Chunk> chunks;
    const int chunkCount = 1 + static_cast<int>(rng() % 8);
    for (int chunkIndex = 0; chunkIndex < chunkCount; ++chunkIndex) {
      Chunk chunk;
      chunk.reads = 1 + static_cast<int>(rng() % 5);
      const int appendCount = 1 + static_cast<int>(rng() % 8);
      for (int index = 0; index < appendCount; ++index) chunk.append.push_back(randomOperation(rng));
      chunks.push_back(std::move(chunk));
    }
    const int removal = static_cast<int>(rng() % 100);

    struct Value {
      int value = 1;
      std::vector<int> order;
      bool operator==(const Value &) const = default;
    };

    int calls = 0;
    Interface<Value, Value *>::Options options;
    options.initial = [] { return Value{1, {}}; };
    options.editor = [](Value &value) { return &value; };
    auto state = create<Value, Value *>(std::move(options));
    std::vector<Registration> registrations;
    struct Retained {
      std::shared_ptr<const Value> value;
      Value snapshot;
    };
    std::vector<Retained> retained;
    auto remember = [&] {
      auto value = state.get();
      retained.push_back(Retained{value, *value});
    };
    int settled = 0;

    batch([&] {
      for (const Chunk &chunk : chunks) {
        const int before = calls;
        for (const Operation &operation : chunk.append) {
          registrations.push_back(state.transform([&calls, operation](Value *&editor) {
            ++calls;
            editor->value = applyOperation(editor->value, operation);
            editor->order.push_back(static_cast<int>(editor->order.size()));
          }));
        }
        CHECK(calls == before);
        state.get();
        CHECK(calls == before + static_cast<int>(registrations.size()));
        for (int read = 0; read < chunk.reads; ++read) {
          auto again = state.get();
          CHECK(again == state.get());
        }
        CHECK(calls == before + static_cast<int>(registrations.size()));
        remember();
      }

      auto removed = registrations[static_cast<std::size_t>(removal) % registrations.size()];
      removed.dispose();
      const int before = calls;
      state.get();
      CHECK(calls == before + static_cast<int>(registrations.size()) - 1);
      remember();

      const int replayed = calls;
      removed.dispose();
      state.get();
      CHECK(calls == replayed);

      state.reload();
      state.reload();
      CHECK(calls == replayed);
      settled = replayed;
    });
    CHECK(calls == settled + static_cast<int>(registrations.size()) - 1);
    state.get();
    CHECK(calls == settled + static_cast<int>(registrations.size()) - 1);

    std::set<const Value *> unique;
    for (const auto &entry : retained) {
      CHECK(*entry.value == entry.snapshot);
      unique.insert(entry.value.get());
    }
    CHECK(unique.size() == retained.size());
  }
}
