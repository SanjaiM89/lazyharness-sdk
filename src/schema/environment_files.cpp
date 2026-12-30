#include "schema/environment_files.hpp"

#include <utility>
#include <variant>

namespace lazycode::schema::environment {

asio::awaitable<Result<FileType, FileError>> typeFollowing(Files &files, const std::string &path) {
  using ResultType = Result<FileType, FileError>;
  auto info = co_await files.stat(path);
  if (!info) co_return ResultType::err(std::move(info).error());
  if (info.value().type != FileType::symlink) co_return ResultType::ok(info.value().type);

  auto read = co_await files.read(path, ReadRange{0, 0});
  if (read) co_return ResultType::ok(read.value().info.type);
  if (std::holds_alternative<WrongKind>(read.error())) {
    co_return ResultType::ok(std::get<WrongKind>(read.error()).actual);
  }
  co_return ResultType::err(std::move(read).error());
}

asio::awaitable<Result<bool, FileError>> exists(Files &files, const std::string &path) {
  using ResultType = Result<bool, FileError>;
  auto kind = co_await typeFollowing(files, path);
  if (kind) co_return ResultType::ok(true);
  if (std::holds_alternative<NotFound>(kind.error())) co_return ResultType::ok(false);
  co_return ResultType::err(std::move(kind).error());
}

util::Stream<std::vector<std::uint8_t>, FileError> stream(Files &files, const std::string &path,
                                                          std::optional<StreamOptions> options) {
  if (files.stream) return files.stream(path, options);
  return paginate<FileError>(
      options, [] { return REMOTE_CHUNK_BYTES; },
      [&files, path](double offset, double length)
          -> asio::awaitable<Result<std::vector<std::uint8_t>, FileError>> {
        using ResultType = Result<std::vector<std::uint8_t>, FileError>;
        auto result = co_await files.read(path, ReadRange{offset, length});
        if (!result) co_return ResultType::err(std::move(result).error());
        co_return ResultType::ok(std::move(result).value().bytes);
      });
}

}  // namespace lazycode::schema::environment
