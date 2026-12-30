#pragma once

#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "util/result.hpp"

namespace lazycode::schema::filesystem::fff {

template <class T>
using Result = lazycode::Result<T, std::string>;

struct Init {
  std::string basePath;
  std::optional<bool> aiMode;
  std::optional<bool> disableMmapCache;
  std::optional<bool> disableContentIndexing;

  bool operator==(const Init &) const = default;
};

struct SearchOptions {
  std::optional<std::string> currentFile;
  std::optional<int> pageIndex;
  std::optional<int> pageSize;

  bool operator==(const SearchOptions &) const = default;
};

struct File {
  std::string relativePath;

  bool operator==(const File &) const = default;
};

struct Directory {
  std::string relativePath;

  bool operator==(const Directory &) const = default;
};

struct Mixed {
  enum class Type { file, directory };
  Type type = Type::file;
  std::variant<File, Directory> item;

  bool operator==(const Mixed &) const = default;
};

struct Score {
  double total = 0;

  bool operator==(const Score &) const = default;
};

struct Search {
  std::vector<File> items;
  std::vector<Score> scores;

  bool operator==(const Search &) const = default;
};

struct DirSearch {
  std::vector<Directory> items;
  std::vector<Score> scores;

  bool operator==(const DirSearch &) const = default;
};

struct MixedSearch {
  std::vector<Mixed> items;
  std::vector<Score> scores;

  bool operator==(const MixedSearch &) const = default;
};

// Native file finder contract. Implementations own scanner/watcher resources
// until destroy is called.
class Picker {
 public:
  virtual ~Picker() = default;
  virtual void destroy() = 0;
  virtual bool isScanning() const = 0;
  virtual Result<Search> fileSearch(const std::string &query, const SearchOptions &options = {}) = 0;
  virtual Result<DirSearch> directorySearch(const std::string &query, const SearchOptions &options = {}) = 0;
  virtual Result<MixedSearch> mixedSearch(const std::string &query, const SearchOptions &options = {}) = 0;
};

class Backend {
 public:
  virtual ~Backend() = default;
  virtual bool isAvailable() const = 0;
  virtual Result<std::unique_ptr<Picker>> create(const Init &options) = 0;
};

// Bound runtime adapter: availability and creation delegate to the backend, or
// report unavailability when no backend is present.
class Adapter {
 public:
  bool available() const;
  Result<std::unique_ptr<Picker>> create(const Init &options) const;

 private:
  friend Adapter bind(std::shared_ptr<Backend> backend, std::string unavailable);
  Adapter(std::shared_ptr<Backend> backend, std::string unavailable)
      : backend_(std::move(backend)), unavailable_(std::move(unavailable)) {}
  std::shared_ptr<Backend> backend_;
  std::string unavailable_;
};

Adapter bind(std::shared_ptr<Backend> backend, std::string unavailable = "fff unavailable");

// No fff backend exists on the workerd runtime.
Adapter workerd();

}  // namespace lazycode::schema::filesystem::fff
