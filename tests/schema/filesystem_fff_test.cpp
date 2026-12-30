#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "schema/filesystem_fff.hpp"

namespace {

using namespace lazycode::schema::filesystem::fff;

class FakePicker final : public Picker {
 public:
  void destroy() override { destroyed = true; }
  bool isScanning() const override { return scanning; }
  Result<Search> fileSearch(const std::string &query, const SearchOptions &options) override {
    fileQueries.push_back({query, options});
    return Search{files, {{1.5}}};
  }
  Result<DirSearch> directorySearch(const std::string &query, const SearchOptions &options) override {
    directoryQueries.push_back({query, options});
    return DirSearch{directories, {{2.5}}};
  }
  Result<MixedSearch> mixedSearch(const std::string &query, const SearchOptions &options) override {
    mixedQueries.push_back({query, options});
    return MixedSearch{mixed, {{3.5}}};
  }

  bool scanning = false;
  bool destroyed = false;
  std::vector<std::pair<std::string, SearchOptions>> fileQueries;
  std::vector<std::pair<std::string, SearchOptions>> directoryQueries;
  std::vector<std::pair<std::string, SearchOptions>> mixedQueries;
  std::vector<File> files{{"src/a.ts"}};
  std::vector<Directory> directories{{"src"}};
  std::vector<Mixed> mixed{{Mixed::Type::file, File{"README.md"}}};
};

class FakeBackend final : public Backend {
 public:
  bool isAvailable() const override { return available; }
  Result<std::unique_ptr<Picker>> create(const Init &input) override {
    inits.push_back(input);
    if (fail) return Result<std::unique_ptr<Picker>>::err(failure);
    auto picker = std::make_unique<FakePicker>();
    last = picker.get();
    return Result<std::unique_ptr<Picker>>::ok(std::move(picker));
  }

  bool available = true;
  bool fail = false;
  std::string failure = "create failed";
  std::vector<Init> inits;
  FakePicker *last = nullptr;
};

}  // namespace

TEST_CASE("fff binding reports unavailable backends and workerd runtime",
          "[schema][filesystem-fff]") {
  const Adapter missing = lazycode::schema::filesystem::fff::bind(nullptr);
  CHECK_FALSE(missing.available());
  const auto missingCreate = missing.create(Init{"/work"});
  REQUIRE_FALSE(missingCreate.hasValue());
  CHECK(missingCreate.error() == "fff unavailable");

  const Adapter custom = lazycode::schema::filesystem::fff::bind(nullptr, "fff unavailable on this host");
  const auto customCreate = custom.create(Init{"/work"});
  REQUIRE_FALSE(customCreate.hasValue());
  CHECK(customCreate.error() == "fff unavailable on this host");

  const Adapter workerdAdapter = workerd();
  CHECK_FALSE(workerdAdapter.available());
  const auto workerdCreate = workerdAdapter.create(Init{"/work"});
  REQUIRE_FALSE(workerdCreate.hasValue());
  CHECK(workerdCreate.error() == "fff unavailable on workerd runtime");
}

TEST_CASE("fff binding forwards availability and init options to the backend",
          "[schema][filesystem-fff]") {
  auto backend = std::make_shared<FakeBackend>();
  const Adapter adapter = lazycode::schema::filesystem::fff::bind(backend);
  CHECK(adapter.available());

  backend->available = false;
  CHECK_FALSE(adapter.available());
  backend->available = true;

  Init options;
  options.basePath = "/work/project";
  options.aiMode = true;
  options.disableMmapCache = true;
  options.disableContentIndexing = true;
  const auto created = adapter.create(options);
  REQUIRE(created.hasValue());
  REQUIRE(backend->inits.size() == 1);
  CHECK(backend->inits[0] == options);
  CHECK(created.value() != nullptr);

  backend->fail = true;
  const auto failed = adapter.create(Init{"/other"});
  REQUIRE_FALSE(failed.hasValue());
  CHECK(failed.error() == "create failed");
}

TEST_CASE("fff picker searches return files, directories and mixed entries",
          "[schema][filesystem-fff]") {
  auto backend = std::make_shared<FakeBackend>();
  const Adapter adapter = lazycode::schema::filesystem::fff::bind(backend);
  auto created = adapter.create(Init{"/work"});
  REQUIRE(created.hasValue());
  std::unique_ptr<Picker> picker = std::move(created).value();
  REQUIRE(backend->last != nullptr);

  CHECK_FALSE(picker->isScanning());
  backend->last->scanning = true;
  CHECK(picker->isScanning());

  const SearchOptions options{"src/current.ts", 1, 25};
  const auto files = picker->fileSearch("a", options);
  REQUIRE(files.hasValue());
  CHECK(files.value().items == std::vector<File>{{"src/a.ts"}});
  CHECK(files.value().scores == std::vector<Score>{{1.5}});
  REQUIRE(backend->last->fileQueries.size() == 1);
  CHECK(backend->last->fileQueries[0].first == "a");
  CHECK(backend->last->fileQueries[0].second == options);

  const auto directories = picker->directorySearch("s", SearchOptions{});
  REQUIRE(directories.hasValue());
  CHECK(directories.value().items == std::vector<Directory>{{"src"}});
  CHECK(directories.value().scores == std::vector<Score>{{2.5}});

  const auto mixed = picker->mixedSearch("r", SearchOptions{});
  REQUIRE(mixed.hasValue());
  REQUIRE(mixed.value().items.size() == 1);
  CHECK(mixed.value().items[0].type == Mixed::Type::file);
  CHECK(std::get<File>(mixed.value().items[0].item).relativePath == "README.md");
  CHECK(mixed.value().scores == std::vector<Score>{{3.5}});

  picker->destroy();
  CHECK(backend->last->destroyed);
}
