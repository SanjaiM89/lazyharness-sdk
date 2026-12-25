#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <functional>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

#include "schema/codemode_diffs.hpp"
#include "schema/tool_file_diff.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::codemode_diffs;

namespace {

tool::Result patchResult(std::initializer_list<file_diff::Info> files) {
  Json encoded = Json::array();
  for (const file_diff::Info &file : files) encoded.push_back(encode(file));
  tool::Result result;
  result.output = Json::object();
  result.metadata = tool::Metadata{{"files", std::move(encoded)}};
  return result;
}

tool::Result outputResult(const std::string &output) {
  tool::Result result;
  result.output = Json(output);
  return result;
}

}  // namespace

TEST_CASE("two patches to one file are two changes, in order, each with the diff its result returned", "[codemode-diffs]") {
  Collector diffs = make();
  const file_diff::Info first = tool_file_diff::fileDiff("src/app.ts", "one\ntwo\n", "one\nTWO\n");
  const file_diff::Info second = tool_file_diff::fileDiff("src/app.ts", "one\nTWO\n", "one\nTWO\nthree\n");
  const auto call = [&](const file_diff::Info &file) {
    around(diffs, "patch", Json::object(), patchResult({file}));
  };
  call(first);
  call(second);

  const std::vector<File> expected = {
      File{"src/app.ts", Status::modified, 1.0, 1.0, first.patch},
      File{"src/app.ts", Status::modified, 1.0, 0.0, second.patch},
  };
  CHECK(diffs.files() == expected);
}

TEST_CASE("an edit's result gives its diff; a write's created file counts its content, an overwrite keeps no counts", "[codemode-diffs]") {
  const file_diff::Info edit = tool_file_diff::fileDiff("a.ts", "a\n", "b\n");
  CHECK(changes("edit", Json::object(), patchResult({edit})) ==
        std::vector<File>{File{"a.ts", Status::modified, 1.0, 1.0, edit.patch}});

  const std::vector<File> created = changes(
      "write", Json{{"path", "n.md"}, {"content", "# N\nx\n"}},
      outputResult("Created file successfully: n.md"));
  const file_diff::Info createdDiff = tool_file_diff::fileDiff("n.md", "", "# N\nx\n", Status::added);
  CHECK(created == std::vector<File>{File{"n.md", Status::added, 2.0, 0.0, createdDiff.patch}});

  CHECK(changes("write", Json{{"path", "n.md"}, {"content", "y\n"}},
                outputResult("Wrote file successfully: n.md")) ==
        std::vector<File>{File{"n.md", Status::modified, std::nullopt, std::nullopt, std::nullopt}});
  CHECK(changes("read", Json{{"path", "a.ts"}}, patchResult({edit})).empty());
}

TEST_CASE("a Bun write reuses its permission diff, an append counts its lines, and a delete has no counts", "[codemode-diffs]") {
  Collector diffs = make();
  const Target target{"log.txt"};
  const file_diff::Info preview = tool_file_diff::fileDiff("log.txt", "", "one\n", Status::added);

  written(&diffs, target, Status::added, preview);
  appended(&diffs, target, Status::modified, "two\nthree\n");
  written(&diffs, target, Status::modified, std::nullopt);
  record(&diffs, File{"gone.txt", Status::deleted, std::nullopt, std::nullopt, std::nullopt});

  const std::vector<File> expected = {
      File{"log.txt", Status::added, 1.0, 0.0, preview.patch},
      File{"log.txt", Status::modified, 2.0, 0.0, std::nullopt},
      File{"log.txt", Status::modified, std::nullopt, std::nullopt, std::nullopt},
      File{"gone.txt", Status::deleted, std::nullopt, std::nullopt, std::nullopt},
  };
  CHECK(diffs.files() == expected);
}

TEST_CASE("an overwrite that changed nothing is no change", "[codemode-diffs]") {
  Collector diffs = make();
  const Target target{"same.txt"};
  written(&diffs, target, Status::modified, tool_file_diff::fileDiff("same.txt", "a\n", "a\n"));
  CHECK(diffs.files().empty());
}

TEST_CASE("the patch budget and the change cap apply as changes arrive", "[codemode-diffs]") {
  Collector diffs = make();
  const std::string big(MAX_PATCH_BYTES, 'x');
  diffs.record(File{"small.txt", Status::added, 1.0, 0.0, std::string("+a")});
  diffs.record(File{"big.txt", Status::added, 1.0, 0.0, big});
  diffs.record(File{"after.txt", Status::added, 1.0, 0.0, std::string("+b")});

  const auto files = diffs.files();
  REQUIRE(files.size() == 3);
  CHECK(files[0].file == "small.txt");
  CHECK(files[0].patch.has_value());
  CHECK(files[1].file == "big.txt");
  CHECK_FALSE(files[1].patch.has_value());
  CHECK(files[2].file == "after.txt");
  CHECK(files[2].patch.has_value());

  for (std::size_t index = 0; index < MAX_FILES; ++index) {
    diffs.record(File{"f" + std::to_string(index) + ".txt", Status::deleted, std::nullopt, std::nullopt, std::nullopt});
  }
  CHECK(diffs.files().size() == MAX_FILES);
}

TEST_CASE("collector saves, restores, and encodes its state", "[codemode-diffs]") {
  int notifications = 0;
  Collector diffs = make([&notifications] { ++notifications; });
  record(&diffs, File{"a.txt", Status::added, 1.0, 0.0, std::string("+x")});
  CHECK(notifications == 1);
  CHECK(diffs.state().budget == static_cast<double>(MAX_PATCH_BYTES) - 2.0);

  const State saved = diffs.state();
  const Json encoded = encode(saved);
  CHECK(encoded["files"].is_array());
  CHECK(encoded["files"].size() == 1);
  CHECK(encoded["budget"] == saved.budget);
  const auto decoded = decode<State>(encoded);
  REQUIRE(decoded.hasValue());
  CHECK(decoded.value() == saved);

  Collector restored = make(std::function<void()>(), saved);
  CHECK(restored.files() == saved.files);

  State tiny = saved;
  tiny.budget = 1.0;
  Collector limited = make(std::function<void()>(), tiny);
  limited.record(File{"b.txt", Status::added, 1.0, 0.0, std::string("+xy")});
  REQUIRE(limited.files().size() == 2);
  CHECK_FALSE(limited.files().back().patch.has_value());

  auto withoutStatus = decode<File>(Json{{"file", "a.txt"}});
  REQUIRE(withoutStatus.hasValue() == false);
  CHECK_FALSE(decode<File>(Json{{"file", "a.txt"}, {"status", "modified"}, {"patch", nullptr}}).hasValue());
  CHECK(decode<File>(Json{{"file", "a.txt"}, {"status", "deleted"}, {"extra", 1}}).hasValue());
}
