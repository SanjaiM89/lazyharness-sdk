#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/machine_instructions.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::machine_instructions;
namespace instructions = lazycode::util::instructions;

namespace {

Entry usable(const std::string &name) { return Entry{name, Availability::usable}; }
Entry needsYou(const std::string &name) { return Entry{name, Availability::needsYou}; }

std::string guidance(const std::string &first) {
  return "Name one in a path, as in " + first +
         ":/work/file, for the read, write, edit and patch tools, and as the shell tool's workdir to run a command "
         "there. Only these listed machines can be named in paths; use the shell tool (such as ssh) for any other "
         "host. A machine path is absolute or starts with ~/ for that machine's home. grep and glob cannot search "
         "another machine; run a search command there with the shell tool instead. A machine may be offline; the "
         "tool says so when it is.";
}

}  // namespace

TEST_CASE("MachineInstructions names the machines, sorted, with the first one in the example path",
          "[machine-instructions]") {
  const std::vector<Entry> entries = {usable("box"), usable("pro")};
  CHECK(render(entries) == "Other machines are available: box, pro.\n" + guidance("box"));

  const auto list = load(entries);
  const auto observed = instructions::read(list);
  REQUIRE(observed.size() == 1);
  CHECK(observed.front().key == "core/machines/v2");
  const std::map<std::string, Json> values = {{"core/machines/v2", std::get<Json>(observed.front().value)}};
  CHECK(instructions::join(instructions::renderInitial(list, values)) ==
        "Other machines are available: box, pro.\n" + guidance("box"));
}

TEST_CASE("MachineInstructions announces deltas, then suppresses the update when availability is unchanged",
          "[machine-instructions]") {
  const auto list = load({usable("gpu"), usable("pro")});
  const std::map<std::string, Json> initialValues = {
      {"core/machines/v2", encodeValue(std::vector<Entry>{usable("gpu")})}};
  const auto initialized = instructions::join(instructions::renderInitial(list, initialValues));
  CHECK(initialized == "Other machines are available: gpu.\n"
                       "Name one in a path, as in gpu:/work/file, for the read, write, edit and patch tools, and as "
                       "the shell tool's workdir to run a command there. Only these listed machines can be named in "
                       "paths; use the shell tool (such as ssh) for any other host. A machine path is absolute or "
                       "starts with ~/ for that machine's home. grep and glob cannot search another machine; run a "
                       "search command there with the shell tool instead. A machine may be offline; the tool says so "
                       "when it is.");

  const std::map<std::string, Json> previous = {
      {"core/machines/v2", encodeValue(std::vector<Entry>{usable("gpu")})}};
  const std::map<std::string, std::optional<Json>> addedDelta = {
      {"core/machines/v2", encodeValue(std::vector<Entry>{usable("gpu"), usable("pro")})}};
  CHECK(instructions::renderUpdate(list, previous, addedDelta) ==
        "New machines are available in addition to those previously listed:\npro");

  const auto previousAdded = std::map<std::string, Json>{
      {"core/machines/v2", encodeValue(std::vector<Entry>{usable("gpu"), usable("pro")})}};
  const std::map<std::string, std::optional<Json>> removedDelta = {
      {"core/machines/v2", encodeValue(std::vector<Entry>{usable("pro")})}};
  CHECK(instructions::renderUpdate(list, previousAdded, removedDelta) ==
        "The following machines are no longer available and must not be used: gpu.");

  const auto offList = load({});
  const auto observedOff = instructions::read(offList);
  REQUIRE(observedOff.size() == 1);
  CHECK(std::holds_alternative<instructions::Removed>(observedOff.front().value));

  const std::map<std::string, std::optional<Json>> clearDelta = {{"core/machines/v2", std::nullopt}};
  const auto removed = instructions::renderUpdate(offList, previousAdded, clearDelta);
  CHECK(removed == "Other machines are no longer available. Do not use any previously listed machine.");

  const std::map<std::string, std::optional<Json>> unchangedDelta = {
      {"core/machines/v2", encodeValue(std::vector<Entry>{usable("gpu"), usable("pro")})}};
  CHECK(instructions::renderUpdate(list, previousAdded, unchangedDelta) ==
        "The available machines have changed. This list supersedes the previous available machines list.\n"
        "Other machines are available: gpu, pro.\n" + guidance("gpu"));
}

TEST_CASE("MachineInstructions restates the list when the first usable machine appears",
          "[machine-instructions]") {
  const std::vector<Entry> waiting = {needsYou("gpu"), needsYou("pro")};
  CHECK(render(waiting) ==
        "These machines can't be used until someone acts on that machine or this server: gpu, pro.");

  const std::vector<Entry> current = {usable("gpu"), needsYou("pro")};
  CHECK(update(waiting, current) ==
        "The available machines have changed. This list supersedes the previous available machines list.\n"
        "Other machines are available: gpu.\n"
        "Name one in a path, as in gpu:/work/file, for the read, write, edit and patch tools, and as the shell tool's "
        "workdir to run a command there. Only these listed machines can be named in paths; use the shell tool (such "
        "as ssh) for any other host. A machine path is absolute or starts with ~/ for that machine's home. grep and "
        "glob cannot search another machine; run a search command there with the shell tool instead. A machine may "
        "be offline; the tool says so when it is.\n"
        "These machines can't be used until someone acts on that machine or this server: pro.");

  CHECK(update(current, current) ==
        "The available machines have changed. This list supersedes the previous available machines list.\n"
        "Other machines are available: gpu.\n"
        "Name one in a path, as in gpu:/work/file, for the read, write, edit and patch tools, and as the shell tool's "
        "workdir to run a command there. Only these listed machines can be named in paths; use the shell tool (such "
        "as ssh) for any other host. A machine path is absolute or starts with ~/ for that machine's home. grep and "
        "glob cannot search another machine; run a search command there with the shell tool instead. A machine may "
        "be offline; the tool says so when it is.\n"
        "These machines can't be used until someone acts on that machine or this server: pro.");

  const std::vector<Entry> availabilityChanged = {usable("gpu"), needsYou("pro")};
  CHECK(update({usable("gpu"), usable("pro")}, availabilityChanged) ==
        "The following machines have changed. Each entry replaces the previously listed machine with the same name:\n"
        "pro (can't be used until someone acts on that machine or this server)");
}
