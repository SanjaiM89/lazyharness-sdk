#pragma once

#include <asio.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "platform/http_client.hpp"
#include "schema/codec.hpp"
#include "util/fs_util.hpp"
#include "util/layer_node.hpp"
#include "util/path.hpp"

namespace lazycode::util::app_node_platform {

// The low-level fetch behind httpClient, AI providers and remote MCP
// servers. An embedder sets it (for example to a platform::HttpClient bound
// to the server's executor); the graph never creates one itself.
using Fetch = std::function<asio::awaitable<lazycode::Result<platform::HttpResponse, std::string>>(
    platform::HttpRequest request, platform::HttpOptions options)>;

// The graph's HTTP client, exposed under its own service key so it can be
// replaced independently of the low-level fetch.
struct HttpClient {
  Fetch fetch;
};

// The filesystem operations the graph provides. The default forwards to
// fs_util; tests and embedders replace the node with an in-memory table.
struct FileSystem {
  std::function<bool(const std::string &)> exists = fs_util::existsSafe;
  std::function<bool(const std::string &)> isDirectory = fs_util::isDir;
  std::function<bool(const std::string &)> isFile = fs_util::isFile;
  std::function<std::optional<std::string>(const std::string &)> readFile = fs_util::readFileStringSafe;
  std::function<schema::Json(const std::string &)> readJson = fs_util::readJson;
  std::function<void(const std::string &, const schema::Json &, std::optional<int>)> writeJson = fs_util::writeJson;
  std::function<void(const std::string &)> ensureDir = fs_util::ensureDir;
  std::function<void(const std::string &, const std::string &, std::optional<int>)> writeText =
      [](const std::string &path, const std::string &content, std::optional<int> mode) {
        fs_util::writeWithDirs(path, content, mode);
      };
  std::function<void(const std::string &, const std::vector<uint8_t> &, std::optional<int>)> writeBytes =
      [](const std::string &path, const std::vector<uint8_t> &content, std::optional<int> mode) {
        fs_util::writeWithDirs(path, content, mode);
      };
  std::function<std::string(const std::string &)> resolve = fs_util::resolve;
  std::function<std::vector<std::string>(const fs_util::UpOptions &)> up = fs_util::up;
  std::function<std::vector<std::string>(const std::string &, const std::string &, std::optional<std::string>)> findUp =
      [](const std::string &target, const std::string &start, std::optional<std::string> stop) {
        return fs_util::findUp(target, start, stop);
      };
  std::function<std::vector<std::string>(const std::string &, const std::string &, std::optional<std::string>)> globUp =
      [](const std::string &pattern, const std::string &start, std::optional<std::string> stop) {
        return fs_util::globUp(pattern, start, stop);
      };
};

// The path operations the graph provides, over std::filesystem and the
// JavaScript-compatible path helpers.
struct Path {
  std::function<std::string(const std::string &)> resolve = fs_util::resolvePath;
  std::function<std::string(const std::string &)> normalize = fs_util::normalizePath;
  std::function<std::string(std::string_view)> filename = getFilename;
  std::function<std::string(std::string_view)> directory = getDirectory;
  std::function<std::string(const std::vector<std::string> &)> join = [](const std::vector<std::string> &parts) {
    std::filesystem::path result;
    for (const auto &part : parts) result /= part;
    return result.string();
  };
};

// The given fetch, or the Fetch already in scope when the graph is built.
layer_node::Layer fetchLayer(std::optional<Fetch> fetch = std::nullopt);

layer_node::Graph filesystem();
layer_node::Graph path();
layer_node::Graph httpFetch();
// Provided per request, so a caller's context cannot swap the fetch.
layer_node::Graph httpClient();

}  // namespace lazycode::util::app_node_platform
