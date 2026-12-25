#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "schema/state.hpp"

using namespace lazycode::schema::state;

namespace {

struct StringData {
  std::vector<std::string> values;
};

struct StringEditor {
  StringData *data = nullptr;
  void add(const std::string &item) { data->values.push_back(item); }
};

struct NumData {
  int value = 0;
};

using StringState = Interface<StringData, StringEditor>;
using NumState = Interface<NumData, NumData *>;

StringState::Options stringOptions(std::function<void(const StringData &)> notify = {}) {
  StringState::Options options;
  options.initial = [] { return StringData{}; };
  options.editor = [](StringData &data) { return StringEditor{&data}; };
  options.notify = std::move(notify);
  return options;
}

NumState::Options numOptions(int start = 0, std::function<void(const NumData &)> notify = {}) {
  NumState::Options options;
  options.initial = [start] { return NumData{start}; };
  options.editor = [](NumData &data) { return &data; };
  options.notify = std::move(notify);
  return options;
}

void verifyNoncommutativeRemoval(int removed) {
  std::vector<int> calls;
  auto state = create<NumData, NumData *>(numOptions(5));
  std::vector<Registration> registrations;
  batch([&] {
    registrations.push_back(state.transform([&](NumData *&editor) {
      calls.push_back(0);
      editor->value += 1;
    }));
    registrations.push_back(state.transform([&](NumData *&editor) {
      calls.push_back(1);
      editor->value *= 3;
    }));
    registrations.push_back(state.transform([&](NumData *&editor) {
      calls.push_back(2);
      editor->value -= 4;
    }));
  });
  CHECK(state.get()->value == 14);
  auto registration = registrations.at(static_cast<std::size_t>(removed));
  calls.clear();
  registration.dispose();
  CHECK(state.get()->value == std::vector<int>{11, 2, 18}.at(static_cast<std::size_t>(removed)));
  const std::vector<int> all = {0, 1, 2};
  std::vector<int> expected;
  for (int index : all) {
    if (index != removed) expected.push_back(index);
  }
  CHECK(calls == expected);
  calls.clear();
  registration.dispose();
  CHECK(calls.empty());
}

}  // namespace

TEST_CASE("commits a transform atomically when its updater is interrupted", "[state]") {
  bool block = true;
  std::vector<std::string> observed;
  auto options = stringOptions();
  options.notify = [&](const StringData &) {
    observed.push_back("notified");
    if (block) throw Interrupted();
  };
  auto state = create<StringData, StringEditor>(options);
  Registration registration;
  try {
    state.transform([](StringEditor &editor) { editor.add("registered"); }, &registration);
    FAIL("expected interruption");
  } catch (const Interrupted &) {
  }
  CHECK(state.get()->values == std::vector<std::string>{"registered"});
  block = false;
  registration.dispose();
  CHECK(state.get()->values.empty());
}

TEST_CASE("makes current state visible before notifying", "[state]") {
  std::vector<std::vector<std::string>> observed;
  StringState *self = nullptr;
  StringState actual = [&] {
    auto options = stringOptions();
    options.notify = [&](const StringData &) { observed.push_back(self->get()->values); };
    return create<StringData, StringEditor>(options);
  }();
  self = &actual;
  actual.transform([](StringEditor &editor) { editor.add("value"); });
  CHECK(observed == std::vector<std::vector<std::string>>{{"value"}});
}

TEST_CASE("disposes a transform once and rebuilds remaining state", "[state]") {
  auto state = create<StringData, StringEditor>(stringOptions());
  auto first = state.transform([](StringEditor &editor) { editor.add("first"); });
  auto second = state.transform([](StringEditor &editor) { editor.add("second"); });
  CHECK(state.get()->values == std::vector<std::string>{"first", "second"});
  second.dispose();
  CHECK(state.get()->values == std::vector<std::string>{"first"});
  second.dispose();
  CHECK(state.get()->values == std::vector<std::string>{"first"});
  (void)first;
}

TEST_CASE("batches notifications across domains", "[state]") {
  int finalized = 0;
  auto first = create<StringData, StringEditor>(stringOptions([&](const StringData &) { ++finalized; }));
  auto second = create<StringData, StringEditor>(stringOptions([&](const StringData &) { ++finalized; }));
  batch([&] {
    first.transform([](StringEditor &editor) { editor.add("first"); });
    first.transform([](StringEditor &editor) { editor.add("second"); });
    second.transform([](StringEditor &editor) { editor.add("third"); });
    CHECK(finalized == 0);
  });
  CHECK(first.get()->values == std::vector<std::string>{"first", "second"});
  CHECK(second.get()->values == std::vector<std::string>{"third"});
  CHECK(finalized == 2);
}

TEST_CASE("discards reloads and disposals after shutdown while still running cleanup", "[state]") {
  int finalized = 0;
  int disposed = 0;
  auto state = create<StringData, StringEditor>(stringOptions([&](const StringData &) { ++finalized; }));
  auto registration = state.transform([](StringEditor &editor) { editor.add("value"); });
  CHECK(finalized == 1);
  shutdown([&] {
    registration.dispose();
    ++disposed;
  });
  CHECK(disposed == 1);
  CHECK(finalized == 1);
  registration.dispose();
  state.reload();
  CHECK(finalized == 1);
}

TEST_CASE("keeps teardown suppression separate from an enclosing live batch", "[state]") {
  std::vector<std::string> finalized;
  auto closing = create<StringData, StringEditor>(stringOptions([&](const StringData &) { finalized.push_back("closing"); }));
  auto live = create<StringData, StringEditor>(stringOptions([&](const StringData &) { finalized.push_back("live"); }));
  auto closingRegistration = closing.transform([](StringEditor &) {});
  finalized.clear();
  batch([&] {
    live.transform([](StringEditor &) {});
    shutdown([&] { closingRegistration.dispose(); });
  });
  CHECK(finalized == std::vector<std::string>{"live"});
}

TEST_CASE("publishes the initial projection and skips unchanged reloads", "[state]") {
  int notifications = 0;
  std::string label = "first";
  StringState::Options options;
  options.initial = [] { return StringData{}; };
  options.editor = [](StringData &data) { return StringEditor{&data}; };
  options.notify = changes<StringData>(
      [](const StringData &data) {
        std::string out = "[";
        for (std::size_t index = 0; index < data.values.size(); ++index) {
          if (index > 0) out += ",";
          out += "\"" + data.values[index] + "\"";
        }
        out += "]";
        return out;
      },
      [&](const StringData &) { ++notifications; });
  auto state = create<StringData, StringEditor>(options);
  state.transform([](StringEditor &) {});
  CHECK(notifications == 1);
  state.reload();
  CHECK(notifications == 1);
  state.transform([&](StringEditor &editor) { editor.add(label); });
  CHECK(notifications == 2);
  state.reload();
  CHECK(notifications == 2);
  label = "second";
  state.reload();
  CHECK(notifications == 3);
}

TEST_CASE("leaves a retained value untouched when later registrations rebuild", "[state]") {
  struct Data {
    std::vector<std::string> values;
    std::map<std::string, int> tags;
  };
  auto state = create<Data, Data *>(Interface<Data, Data *>::Options{
      .initial = [] { return Data{}; },
      .editor = [](Data &data) { return &data; },
  });
  batch([&] {
    state.transform([](Data *&editor) {
      editor->values.push_back("first");
      editor->tags["first"] = 1;
    });
    auto retained = state.get();
    CHECK(state.get() == retained);
    state.transform([](Data *&editor) {
      editor->values.push_back("second");
      editor->tags["second"] = 2;
    });
    auto current = state.get();
    CHECK(current != retained);
    CHECK(current->values == std::vector<std::string>{"first", "second"});
    CHECK(current->tags == std::map<std::string, int>{{"first", 1}, {"second", 2}});
    CHECK(retained->values == std::vector<std::string>{"first"});
    CHECK(retained->tags == std::map<std::string, int>{{"first", 1}});
  });
}

TEST_CASE("recreates the editor with every rebuild", "[state]") {
  struct Data {
    std::vector<int> values;
  };
  struct Editor {
    Data *data = nullptr;
    int sequence = 0;
    void add() { data->values.push_back(++sequence); }
  };
  int drafts = 0;
  auto state = create<Data, Editor>(Interface<Data, Editor>::Options{
      .initial = [] { return Data{}; },
      .editor = [&](Data &data) {
        ++drafts;
        return Editor{&data, 0};
      },
  });
  batch([&] {
    state.transform([](Editor &editor) { editor.add(); });
    CHECK(state.get()->values == std::vector<int>{1});
    CHECK(drafts == 1);
    state.transform([](Editor &editor) { editor.add(); });
    CHECK(state.get()->values == std::vector<int>{1, 2});
    CHECK(drafts == 2);
    state.reload();
    CHECK(state.get()->values == std::vector<int>{1, 2});
    CHECK(drafts == 3);
  });
}

TEST_CASE("rebuilds lazily on read and notifies even without a final read", "[state]") {
  std::vector<std::string> calls;
  std::vector<std::vector<std::string>> notifications;
  StringState::Options options;
  options.initial = [] { return StringData{}; };
  options.editor = [](StringData &data) { return StringEditor{&data}; };
  options.notify = [&](const StringData &value) { notifications.push_back(value.values); };
  auto state = create<StringData, StringEditor>(options);
  CHECK(state.get()->values.empty());
  batch([&] {});
  CHECK(notifications.empty());

  batch([&] {
    state.transform([&](StringEditor &editor) {
      calls.push_back("first");
      editor.add("first");
    });
    state.transform([&](StringEditor &editor) {
      calls.push_back("second");
      editor.add("second");
    });
    CHECK(calls.empty());
    auto view = state.get();
    CHECK(view->values == std::vector<std::string>{"first", "second"});
    CHECK(state.get() == view);
    CHECK(calls == std::vector<std::string>{"first", "second"});
    state.transform([&](StringEditor &editor) {
      calls.push_back("third");
      editor.add("third");
    });
    CHECK(calls == std::vector<std::string>{"first", "second"});
    CHECK(state.get() != view);
    CHECK(state.get()->values == std::vector<std::string>{"first", "second", "third"});
    CHECK(view->values == std::vector<std::string>{"first", "second"});
    CHECK(calls == std::vector<std::string>{"first", "second", "first", "second", "third"});
    state.transform([&](StringEditor &editor) {
      calls.push_back("fourth");
      editor.add("fourth");
    });
    CHECK(notifications.empty());
  });
  CHECK(std::vector<std::string>(calls.begin() + 5, calls.end()) ==
        std::vector<std::string>{"first", "second", "third", "fourth"});
  CHECK(notifications == std::vector<std::vector<std::string>>{{"first", "second", "third", "fourth"}});
}

TEST_CASE("replays every callback after each change outside a batch", "[state]") {
  std::vector<int> calls;
  auto state = create<NumData, NumData *>(numOptions(2));
  state.transform([&](NumData *&editor) {
    calls.push_back(1);
    editor->value += 3;
  });
  state.transform([&](NumData *&editor) {
    calls.push_back(2);
    editor->value *= 4;
  });
  CHECK(calls == std::vector<int>{1, 1, 2});
  CHECK(state.get()->value == 20);
  CHECK(calls == std::vector<int>{1, 1, 2});
  state.transform([&](NumData *&editor) {
    calls.push_back(3);
    editor->value -= 1;
  });
  CHECK(state.get()->value == 19);
  CHECK(calls == std::vector<int>{1, 1, 2, 1, 2, 3});
}

TEST_CASE("rebuilds noncommutative edits after removing position 0", "[state]") {
  verifyNoncommutativeRemoval(0);
}

TEST_CASE("rebuilds noncommutative edits after removing position 1", "[state]") {
  verifyNoncommutativeRemoval(1);
}

TEST_CASE("rebuilds noncommutative edits after removing position 2", "[state]") {
  verifyNoncommutativeRemoval(2);
}

TEST_CASE("keeps equal callback registrations independently disposable", "[state]") {
  auto state = create<NumData, NumData *>(numOptions(0));
  std::function<void(NumData *&)> callback = [](NumData *&editor) { ++editor->value; };
  auto first = state.transform(callback);
  auto second = state.transform(callback);
  CHECK(state.get()->value == 2);
  first.dispose();
  CHECK(state.get()->value == 1);
  first.dispose();
  CHECK(state.get()->value == 1);
  second.dispose();
  CHECK(state.get()->value == 0);
}

TEST_CASE("does not evaluate a pending callback removed before the first read", "[state]") {
  int calls = 0;
  auto state = create<NumData, NumData *>(numOptions(0));
  batch([&] {
    auto registration = state.transform([&](NumData *&) { ++calls; });
    registration.dispose();
    CHECK(state.get()->value == 0);
  });
  CHECK(calls == 0);
}

TEST_CASE("invalidates on reload and reads new inputs", "[state]") {
  int source = 1;
  int calls = 0;
  int notifications = 0;
  auto options = numOptions(0, [&](const NumData &) { ++notifications; });
  auto state = create<NumData, NumData *>(options);
  state.transform([&](NumData *&editor) {
    ++calls;
    editor->value += source;
  });
  notifications = 0;
  source = 2;
  state.reload();
  CHECK(state.get()->value == 2);
  CHECK(calls == 2);
  CHECK(notifications == 1);

  batch([&] {
    source = 3;
    state.reload();
    CHECK(state.get()->value == 3);
    state.transform([](NumData *&editor) { editor->value *= 10; });
    CHECK(state.get()->value == 30);
    CHECK(calls == 4);
    CHECK(notifications == 1);
  });
  CHECK(notifications == 2);
}

TEST_CASE("resamples a changing initial value even when there are no transforms", "[state]") {
  int source = 1;
  NumState::Options options;
  options.initial = [&] { return NumData{source}; };
  options.editor = [](NumData &data) { return &data; };
  auto state = create<NumData, NumData *>(options);
  CHECK(state.get()->value == 1);
  source = 2;
  CHECK(state.get()->value == 1);
  batch([&] {
    state.reload();
    CHECK(state.get()->value == 2);
  });
}

TEST_CASE("keeps the previous value when a rebuild throws and retries on the next read", "[state]") {
  bool fail = true;
  struct Data {
    std::vector<std::string> values;
  };
  int inits = 0;
  auto valuesState = create<Data, Data *>(Interface<Data, Data *>::Options{
      .initial = [&] {
        ++inits;
        return Data{};
      },
      .editor = [](Data &data) { return &data; },
  });
  valuesState.transform([](Data *&editor) { editor->values.push_back("first"); });
  auto before = valuesState.get();
  CHECK(inits == 2);
  batch([&] {
    valuesState.transform([&](Data *&editor) {
      editor->values.push_back("second");
      if (fail) throw std::runtime_error("failed edit");
    });
    CHECK_THROWS_WITH(valuesState.get(), "failed edit");
    CHECK(inits == 3);
    CHECK_THROWS_WITH(valuesState.get(), "failed edit");
    CHECK(inits == 4);
    CHECK(before->values == std::vector<std::string>{"first"});
    fail = false;
    CHECK(valuesState.get()->values == std::vector<std::string>{"first", "second"});
    CHECK(inits == 5);
    valuesState.transform([](Data *&editor) { editor->values.push_back("third"); });
    CHECK(valuesState.get()->values == std::vector<std::string>{"first", "second", "third"});
    CHECK(inits == 6);
  });
}

TEST_CASE("recovers by disposing a failing callback without keeping its partial edits", "[state]") {
  auto state = create<NumData, NumData *>(numOptions(2));
  state.transform([](NumData *&editor) { editor->value *= 3; });
  batch([&] {
    auto failing = state.transform([](NumData *&editor) {
      editor->value += 100;
      throw std::runtime_error("bad callback");
    });
    CHECK_THROWS_WITH(state.get(), "bad callback");
    failing.dispose();
    CHECK(state.get()->value == 6);
    state.transform([](NumData *&editor) { editor->value += 1; });
    CHECK(state.get()->value == 7);
  });
}

TEST_CASE("cancels remaining observers when interrupted during the body, without rolling back registrations", "[state]") {
  std::vector<std::string> observed;
  auto first = create<NumData, NumData *>(numOptions(0, [&](const NumData &) { observed.push_back("first"); }));
  auto second = create<NumData, NumData *>(numOptions(0, [&](const NumData &) { observed.push_back("second"); }));
  try {
    batch([&] {
      first.transform([](NumData *&editor) { ++editor->value; });
      second.transform([](NumData *&editor) { ++editor->value; });
      throw Interrupted();
    });
    FAIL("expected interruption");
  } catch (const Interrupted &) {
  }
  CHECK(first.get()->value == 1);
  CHECK(second.get()->value == 1);
  CHECK(observed.empty());
}

TEST_CASE("cancels remaining observers when interrupted during the observer, without rolling back registrations", "[state]") {
  std::vector<std::string> observed;
  bool block = true;
  NumState::Options firstOptions;
  firstOptions.initial = [] { return NumData{0}; };
  firstOptions.editor = [](NumData &data) { return &data; };
  firstOptions.notify = [&](const NumData &) {
    observed.push_back("first");
    if (block) throw Interrupted();
  };
  auto first = create<NumData, NumData *>(firstOptions);
  auto second = create<NumData, NumData *>(numOptions(0, [&](const NumData &) { observed.push_back("second"); }));
  try {
    batch([&] {
      first.transform([](NumData *&editor) { ++editor->value; });
      second.transform([](NumData *&editor) { ++editor->value; });
    });
    FAIL("expected interruption");
  } catch (const Interrupted &) {
  }
  block = false;
  CHECK(first.get()->value == 1);
  CHECK(second.get()->value == 1);
  CHECK(observed == std::vector<std::string>{"first"});
}

TEST_CASE("shares nested live batches and does not retain an escaped batch", "[state]") {
  int notifications = 0;
  auto state = create<NumData, NumData *>(numOptions(0, [&](const NumData &) { ++notifications; }));
  Inherited inherited;
  batch([&] {
    state.transform([](NumData *&editor) { ++editor->value; });
    batch([&] { state.transform([](NumData *&editor) { ++editor->value; }); });
    CHECK(state.get()->value == 2);
    CHECK(notifications == 0);
    inherited = inherit();
  });
  CHECK(notifications == 1);
  inherited([&] { state.transform([](NumData *&editor) { ++editor->value; }); });
  CHECK(state.get()->value == 3);
  CHECK(notifications == 2);
}

TEST_CASE("lets observers read other pending domains and register more edits", "[state]") {
  std::vector<int> observed;
  bool added = false;
  auto other = create<NumData, NumData *>(numOptions(0));
  NumState *self = nullptr;
  auto actual = [&] {
    auto actualOptions = numOptions(0);
    actualOptions.notify = [&](const NumData &) {
      observed.push_back(other.get()->value);
      if (added) return;
      added = true;
      self->transform([](NumData *&) {});
    };
    return create<NumData, NumData *>(actualOptions);
  }();
  self = &actual;
  batch([&] {
    actual.transform([](NumData *&) {});
    other.transform([](NumData *&editor) { editor->value = 42; });
  });
  CHECK(observed == std::vector<int>{42, 42});
}

TEST_CASE("allows an observer to await a nested reload", "[state]") {
  int source = 1;
  bool reloadAgain = false;
  std::vector<int> observed;
  NumState *self = nullptr;
  auto state = [&] {
    auto options = numOptions(0);
    options.initial = [] { return NumData{0}; };
    options.notify = [&](const NumData &) {
      observed.push_back(self->get()->value);
      if (!reloadAgain) return;
      reloadAgain = false;
      source = 3;
      self->reload();
    };
    return create<NumData, NumData *>(options);
  }();
  self = &state;
  state.transform([&](NumData *&editor) { editor->value = source; });
  source = 2;
  reloadAgain = true;
  state.reload();
  CHECK(observed == std::vector<int>{1, 2, 3});
}

TEST_CASE("attempts every domain notification and preserves both batch and observer failures", "[state]") {
  std::vector<std::string> observed;
  bool fail = true;
  auto first = create<NumData, NumData *>(numOptions(0, [&](const NumData &) {
    if (fail) throw std::runtime_error("observer failed");
  }));
  auto second = create<NumData, NumData *>(numOptions(0, [&](const NumData &) { observed.push_back("second"); }));
  bool failed = false;
  std::string messages;
  try {
    batch([&] {
      first.transform([](NumData *&) {});
      second.transform([](NumData *&) {});
      throw std::runtime_error("body failed");
    });
  } catch (const BatchFailure &error) {
    failed = true;
    messages = error.what();
  }
  fail = false;
  CHECK(observed == std::vector<std::string>{"second"});
  CHECK(failed);
  CHECK(messages.find("observer failed") != std::string::npos);
  CHECK(messages.find("body failed") != std::string::npos);
}

TEST_CASE("surfaces a failed reload notification to its caller and recovers on the next reload", "[state]") {
  bool fail = false;
  int notifications = 0;
  auto state = create<NumData, NumData *>(numOptions(0, [&](const NumData &) {
    ++notifications;
    if (fail) throw std::runtime_error("notification failed");
  }));
  state.transform([](NumData *&) {});
  notifications = 0;
  fail = true;
  CHECK_THROWS_WITH(state.reload(), "notification failed");
  CHECK(notifications == 1);
  fail = false;
  state.reload();
  CHECK(notifications == 2);
}

TEST_CASE("detaches every registration of a failed group and refreshes every affected domain", "[state-group]") {
  std::vector<std::string> notices;
  std::vector<Failure> failures;
  std::function<void()> refresh = [] {};
  bool fail = false;
  int calls = 0;
  auto grouped = group([&](const Failure &failure, std::function<void()> changed) {
    failures.push_back(failure);
    refresh = std::move(changed);
  });
  StringState::Options firstOptions = stringOptions([&](const StringData &) { notices.push_back("first"); });
  firstOptions.name = "first";
  auto first = create<StringData, StringEditor>(firstOptions);
  StringState::Options secondOptions = stringOptions([&](const StringData &) { notices.push_back("second"); });
  secondOptions.name = "second";
  auto second = create<StringData, StringEditor>(secondOptions);
  first.transform([](StringEditor &editor) { editor.add("healthy"); });
  Registration registration;
  grouped([&] { registration = first.transform([](StringEditor &editor) { editor.add("grouped"); }); });
  grouped([&] { first.transform([](StringEditor &editor) { editor.add("also grouped"); }); });
  grouped([&] {
    second.transform([&](StringEditor &editor) {
      ++calls;
      editor.add("partial");
      if (fail) throw std::runtime_error("broken");
    });
  });
  auto before = first.get();
  notices.clear();
  fail = true;
  second.reload();
  CHECK(first.get()->values == std::vector<std::string>{"healthy"});
  CHECK(second.get()->values.empty());
  CHECK(before->values == std::vector<std::string>{"healthy", "grouped", "also grouped"});
  REQUIRE(failures.size() == 1);
  CHECK(failures[0].state == "second");
  CHECK(calls == 2);

  notices.clear();
  refresh();
  auto sorted = notices;
  std::sort(sorted.begin(), sorted.end());
  CHECK(sorted == std::vector<std::string>{"first", "second"});
  registration.dispose();
  CHECK(notices.size() == 2);
  grouped([&] { first.transform([](StringEditor &editor) { editor.add("resurrected"); }); });
  CHECK(first.get()->values == std::vector<std::string>{"healthy"});
  CHECK(failures.size() == 1);
}

TEST_CASE("restarts an outer candidate when a nested read disables one of its contributors", "[state-group]") {
  bool fail = false;
  auto grouped = group([](const Failure &, std::function<void()>) {});
  auto inner = create<NumData, NumData *>(numOptions(0));
  auto outer = create<NumData, NumData *>(numOptions(0));
  grouped([&] { outer.transform([](NumData *&editor) { editor->value += 10; }); });
  grouped([&] {
    inner.transform([&](NumData *&editor) {
      editor->value = 5;
      if (fail) throw std::runtime_error("inner failed");
    });
  });
  outer.transform([&](NumData *&editor) { editor->value += inner.get()->value + 1; });
  CHECK(outer.get()->value == 16);
  fail = true;
  batch([&] {
    inner.reload();
    outer.reload();
    CHECK(outer.get()->value == 1);
    CHECK(inner.get()->value == 0);
  });
}

TEST_CASE("disables multiple failing groups once each before publishing a complete fold", "[state-group]") {
  std::vector<std::string> reported;
  auto first = group([&](const Failure &, std::function<void()>) { reported.push_back("first"); });
  auto second = group([&](const Failure &, std::function<void()>) { reported.push_back("second"); });
  auto state = create<StringData, StringEditor>(stringOptions());
  batch([&] {
    first([&] {
      state.transform([](StringEditor &editor) {
        editor.add("first");
        throw std::runtime_error("first failed");
      });
    });
    second([&] {
      state.transform([](StringEditor &editor) {
        editor.add("second");
        throw std::runtime_error("second failed");
      });
    });
    state.transform([](StringEditor &editor) { editor.add("healthy"); });
  });
  CHECK(state.get()->values == std::vector<std::string>{"healthy"});
  CHECK(reported == std::vector<std::string>{"first", "second"});
  state.reload();
  CHECK(reported == std::vector<std::string>{"first", "second"});
}

TEST_CASE("does not disable a group for a notification failure after successful replay", "[state-group]") {
  int reported = 0;
  bool fail = true;
  auto grouped = group([&](const Failure &, std::function<void()>) { ++reported; });
  auto state = create<NumData, NumData *>(numOptions(0, [&](const NumData &) {
    if (fail) throw std::runtime_error("observer failed");
  }));
  try {
    grouped([&] { state.transform([](NumData *&editor) { ++editor->value; }); });
    FAIL("expected observer failure");
  } catch (const std::runtime_error &) {
  }
  CHECK(reported == 0);
  CHECK(state.get()->value == 1);
  fail = false;
  state.reload();
  CHECK(state.get()->value == 1);
}
