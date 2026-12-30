#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "schema/worktree_strategies.hpp"

namespace {

using lazycode::Result;
using lazycode::schema::Json;
using lazycode::schema::worktree::AbsolutePath;
using lazycode::schema::worktree::Info;
using lazycode::schema::worktree::ListEntry;
using lazycode::schema::worktree::strategies::CreateInput;
using lazycode::schema::worktree::strategies::Editor;
using lazycode::schema::worktree::strategies::RemoveInput;
using lazycode::schema::worktree::strategies::Service;
using lazycode::schema::worktree::strategies::Snapshot;
using lazycode::schema::worktree::strategies::Strategy;

Strategy makeStrategy(const std::string &id) {
  Strategy strategy;
  strategy.id = id;
  strategy.create = [id](const CreateInput &input) -> Result<Info, Json> {
    return Info{input.directory};
  };
  strategy.remove = [](const RemoveInput &) -> Result<void, Json> { return Result<void, Json>::ok(); };
  strategy.list = [](const AbsolutePath &directory) -> Result<std::vector<ListEntry>, Json> {
    return std::vector<ListEntry>{ListEntry{directory, ListEntry::Type::root}};
  };
  return strategy;
}

}  // namespace

TEST_CASE("worktree strategies expose location directory and default state directory",
          "[schema][worktree-strategies]") {
  const Strategy git = makeStrategy("git");
  const Service service = make("/global/data", "abcdef123456", "/repo/project", git);

  CHECK(service.directory == "/repo/project");

  const Snapshot snapshot = service.get();
  CHECK(snapshot.directory == "/global/data/worktree/abcdef");
  REQUIRE(snapshot.strategies.size() == 1);
  CHECK(snapshot.strategies.contains("git"));
  CHECK(snapshot.strategies.at("git").id == "git");
  CHECK(snapshot.selected == "git");
  CHECK(service.revision() == 0);
}

TEST_CASE("worktree strategies configure the state directory and revert on dispose",
          "[schema][worktree-strategies]") {
  const Service service = make("/global/data", "abcdef123456", "/repo/project", makeStrategy("git"));

  lazycode::schema::state::Registration configure =
      service.transform([](Editor &editor) { editor.configure("/custom/worktrees"); });
  CHECK(service.get().directory == "/custom/worktrees");
  CHECK(service.directory == "/repo/project");
  CHECK(service.revision() == 1);

  configure.dispose();
  CHECK(service.get().directory == "/global/data/worktree/abcdef");
  CHECK(service.revision() > 1);
}

TEST_CASE("worktree strategies add replaces and selects strategies without duplicates",
          "[schema][worktree-strategies]") {
  const Service service = make("/global/data", "abcdef123456", "/repo/project", makeStrategy("git"));

  service.transform([](Editor &editor) { editor.add(makeStrategy("git")); });
  Snapshot snapshot = service.get();
  REQUIRE(snapshot.strategies.size() == 1);
  CHECK(snapshot.strategies.at("git").id == "git");
  CHECK(snapshot.selected == "git");

  service.transform([](Editor &editor) { editor.add(makeStrategy("custom")); });
  snapshot = service.get();
  REQUIRE(snapshot.strategies.size() == 2);
  CHECK(snapshot.strategies.contains("git"));
  CHECK(snapshot.strategies.contains("custom"));
  CHECK(snapshot.selected == "custom");

  Result<Info, Json> created =
      snapshot.strategies.at("custom").create(CreateInput{"/source", "/source/custom", std::nullopt});
  REQUIRE(created.hasValue());
  CHECK(created.value().directory == "/source/custom");

  service.transform([](Editor &editor) { editor.add(makeStrategy("git")); });
  snapshot = service.get();
  REQUIRE(snapshot.strategies.size() == 2);
  CHECK(snapshot.selected == "git");
}

TEST_CASE("worktree strategies invalidate re-applies transforms on the next read",
          "[schema][worktree-strategies]") {
  const Service service = make("/global/data", "abcdef123456", "/repo/project", makeStrategy("git"));
  service.transform([](Editor &editor) { editor.configure("/custom/worktrees"); });
  CHECK(service.get().directory == "/custom/worktrees");
  const std::uint64_t before = service.revision();

  service.invalidate();
  CHECK(service.revision() == before + 1);
  CHECK(service.get().directory == "/custom/worktrees");
}
