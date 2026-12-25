#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "schema/instructions.hpp"

namespace {

using lazycode::schema::Json;
using namespace lazycode::util::instructions;
using lazycode::schema::instruction::Delta;
using lazycode::schema::instruction::DeltaValue;

DeltaValue hashDelta(const Hash &value) { return DeltaValue{std::optional<Hash>(value), false}; }
DeltaValue removedDelta() { return DeltaValue{std::nullopt, true}; }

struct StringSourceInput {
  std::string key;
  ReadValue<std::string> value;
  std::function<std::string(const std::string &)> initial =
      [](const std::string &value) { return value; };
  std::function<std::optional<std::string>(const std::string &, const std::string &)> changed =
      [](const std::string &, const std::string &current) -> std::optional<std::string> {
    return current;
  };
  std::optional<std::function<std::optional<std::string>(const std::string &)>> removed;
};

List stringSource(StringSourceInput input) {
  Definition<std::string> definition;
  definition.key = std::move(input.key);
  definition.read = [value = std::move(input.value)]() -> ReadValue<std::string> { return value; };
  definition.initial = std::move(input.initial);
  definition.changed = std::move(input.changed);
  definition.removed = std::move(input.removed);
  return make(std::move(definition));
}

struct Item {
  std::string name;
  std::string description;
  bool operator==(const Item &) const = default;
};

}  // namespace

TEST_CASE("reads each source once and derives the initial delta and text", "[instructions]") {
  int reads = 0;
  Definition<std::string> definition{
      .key = "core/date",
      .read =
          [&reads]() -> ReadValue<std::string> {
            reads++;
            return std::string("2026-07-09");
          },
      .initial = [](const std::string &date) { return "Today's date: " + date; },
      .changed =
          [](const std::string &previous, const std::string &current) -> std::optional<std::string> {
        return "The date changed from " + previous + " to " + current;
      },
      .removed = std::nullopt,
  };
  const List instructions = make(std::move(definition));

  const ReadResult observed = read(instructions);
  const Admission admitted = diff(observed);
  const Hash expectedHash = hash(Json("2026-07-09"));
  const Admission expected{
      Delta{{"core/date", hashDelta(expectedHash)}},
      {{expectedHash, Json("2026-07-09")}},
  };

  REQUIRE(reads == 1);
  REQUIRE(admitted == expected);
  REQUIRE(join(renderInitial(instructions, {{"core/date", Json("2026-07-09")}})) ==
          "Today's date: 2026-07-09");
}

TEST_CASE("derives no delta when the encoded value is unchanged", "[instructions]") {
  const List instructions = stringSource({.key = "core/date", .value = std::string("2026-07-09")});
  const Values previous{{"core/date", hash(Json("2026-07-09"))}};
  const Admission admitted = diff(read(instructions), std::optional<Values>(previous));

  const Admission expected;
  REQUIRE(admitted == expected);
}

TEST_CASE("renders a changed value from stored values", "[instructions]") {
  const List instructions = stringSource({
      .key = "core/date",
      .value = std::string("2026-07-10"),
      .changed =
          [](const std::string &previous, const std::string &current) -> std::optional<std::string> {
        return "The date changed from " + previous + " to " + current;
      },
  });
  const Values previous{{"core/date", hash(Json("2026-07-09"))}};
  const Admission admitted = diff(read(instructions), std::optional<Values>(previous));

  const Hash expectedHash = hash(Json("2026-07-10"));
  REQUIRE(admitted.delta == Delta{{"core/date", hashDelta(expectedHash)}});
  REQUIRE(renderUpdate(instructions, {{"core/date", Json("2026-07-09")}},
                       {{"core/date", std::optional<Json>(Json("2026-07-10"))}}) ==
          "The date changed from 2026-07-09 to 2026-07-10");
}

TEST_CASE("admits and renders an observed removal", "[instructions]") {
  const List instructions = stringSource({
      .key = "core/remote",
      .value = removed,
      .removed =
          [](const std::string &previous) -> std::optional<std::string> {
        return "Stop applying " + previous;
      },
  });
  const Values previous{{"core/remote", hash(Json("instructions"))}};
  const Admission admitted = diff(read(instructions), std::optional<Values>(previous));

  const Admission expected{Delta{{"core/remote", removedDelta()}}, {}};
  REQUIRE(admitted == expected);
  REQUIRE(renderUpdate(instructions, {{"core/remote", Json("instructions")}},
                       {{"core/remote", std::optional<Json>(std::nullopt)}}) ==
          "Stop applying instructions");
}

TEST_CASE("treats JSON null as a value rather than a removal", "[instructions]") {
  Definition<Json> definition{
      .key = "api/value",
      .read = []() -> ReadValue<Json> { return Json(nullptr); },
      .initial = [](const Json &current) { return current.dump(); },
      .changed =
          [](const Json &, const Json &current) -> std::optional<std::string> {
        return current.dump();
      },
      .removed =
          [](const Json &) -> std::optional<std::string> {
        return "removed";
      },
  };
  const List instructions = make(std::move(definition));
  const Values previous{{"api/value", hash(Json("previous"))}};
  const Admission admitted = diff(read(instructions), std::optional<Values>(previous));

  const Hash expectedHash = hash(Json(nullptr));
  const Admission expected{
      Delta{{"api/value", hashDelta(expectedHash)}},
      {{expectedHash, Json(nullptr)}},
  };
  REQUIRE(admitted == expected);
  REQUIRE(renderUpdate(instructions, {{"api/value", Json("previous")}},
                       {{"api/value", std::optional<Json>(Json(nullptr))}}) == "null");
}

TEST_CASE("blocks the initial delta while any source is unavailable", "[instructions]") {
  const List instructions = stringSource({.key = "core/remote", .value = unavailable});
  const ReadResult observed = read(instructions);
  bool blocked = false;
  try {
    (void)diff(observed);
  } catch (const InitializationBlocked &error) {
    blocked = true;
    REQUIRE(error.keys == std::vector<Key>{"core/remote"});
    REQUIRE(std::string(error.what()) ==
            "Instruction initialization blocked by unavailable sources: core/remote");
  }
  REQUIRE(blocked);
}

TEST_CASE("keeps the stored value while a source is unavailable mid-session", "[instructions]") {
  const List instructions = stringSource({.key = "core/remote", .value = unavailable});
  const Values previous{{"core/remote", hash(Json("instructions"))}};
  const Admission admitted = diff(read(instructions), std::optional<Values>(previous));

  const Admission expected;
  REQUIRE(admitted == expected);
}

TEST_CASE("does not infer removal when a source is absent from the current version", "[instructions]") {
  const Values previous{{"core/retired", hash(Json("old instructions"))}};
  const Admission admitted = diff(read(empty), std::optional<Values>(previous));

  const Admission expected;
  REQUIRE(admitted == expected);
}

TEST_CASE("renders a newly added source with its initial renderer", "[instructions]") {
  const List instructions = stringSource({
      .key = "core/skills",
      .value = std::string("effect"),
      .initial = [](const std::string &skill) { return "Available skill: " + skill; },
  });

  REQUIRE(renderUpdate(instructions, {},
                       {{"core/skills", std::optional<Json>(Json("effect"))}}) ==
          "Available skill: effect");
}

TEST_CASE("hashes objects independently of key order", "[instructions]") {
  const Hash expected = "21dc66ac9fce28900235d1cf33c48a7d131c80022dfa54990c7ef3070e926210";
  const Json first = Json::parse(R"({"a":1,"b":{"x":true,"y":false}})");
  const Json second = Json::parse(R"({"b":{"y":false,"x":true},"a":1})");
  REQUIRE(hash(first) == expected);
  REQUIRE(hash(second) == expected);
}

TEST_CASE("renders sources in composition order", "[instructions]") {
  const List instructions = combine({
      stringSource({.key = "core/date", .value = std::string("date")}),
      stringSource({.key = "core/location", .value = std::string("location")}),
  });

  REQUIRE(join(renderInitial(instructions, {{"core/date", Json("date")},
                                            {"core/location", Json("location")}})) ==
          "date\n\nlocation");
}

TEST_CASE("rejects duplicate source keys", "[instructions]") {
  bool rejected = false;
  try {
    (void)combine({
        stringSource({.key = "core/date", .value = std::string("one")}),
        stringSource({.key = "core/date", .value = std::string("two")}),
    });
  } catch (const DuplicateKeyError &error) {
    rejected = true;
    REQUIRE(error.key == "core/date");
    REQUIRE(std::string(error.what()) == "Duplicate instruction key: core/date");
  }
  REQUIRE(rejected);
}

TEST_CASE("rejects empty model-visible renderings while allowing silent updates", "[instructions]") {
  const List emptySource = stringSource({
      .key = "core/empty",
      .value = std::string("value"),
      .initial = [](const std::string &) { return std::string(); },
      .changed =
          [](const std::string &, const std::string &) -> std::optional<std::string> {
        return std::string();
      },
  });
  const List silent = stringSource({
      .key = "core/silent",
      .value = std::string("value"),
      .changed =
          [](const std::string &, const std::string &) -> std::optional<std::string> {
        return std::nullopt;
      },
  });

  REQUIRE_THROWS_WITH(renderInitial(emptySource, {{"core/empty", Json("value")}}),
                      Catch::Matchers::Equals("Instruction source core/empty rendered an empty initial"));
  REQUIRE_THROWS_WITH(renderUpdate(emptySource, {{"core/empty", Json("before")}},
                                   {{"core/empty", std::optional<Json>(Json("after"))}}),
                      Catch::Matchers::Equals("Instruction source core/empty rendered an empty changed"));
  REQUIRE(renderUpdate(silent, {{"core/silent", Json("before")}},
                       {{"core/silent", std::optional<Json>(Json("after"))}}) == "");
}

TEST_CASE("diffs list values by key", "[instructions]") {
  const std::vector<Item> previous = {
      {"effect", "Build with Effect"},
      {"retired", "Old"},
  };
  const std::vector<Item> current = {
      {"effect", "Build with Effect v4"},
      {"writing", "Write prose"},
  };

  const DiffByKey<Item> difference =
      diffByKey(previous, current, [](const Item &value) { return value.name; },
                [](const Item &before, const Item &after) {
                  return before.description != after.description;
                });

  REQUIRE(difference.added == std::vector<Item>{{"writing", "Write prose"}});
  REQUIRE(difference.removed == std::vector<Item>{{"retired", "Old"}});
  REQUIRE(difference.changed ==
          std::vector<std::pair<Item, Item>>{
              {{"effect", "Build with Effect"}, {"effect", "Build with Effect v4"}}});
}
