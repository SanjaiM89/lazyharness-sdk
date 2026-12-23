#pragma once

// A persistent npm registry for install tests: one scoped packument, its
// tarballs, and counters for audit and packument traffic.

#include <openssl/evp.h>

#include <asio.hpp>
#include <nlohmann/json.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>

#include "support/http_test_server.hpp"
#include "util/npm.hpp"

namespace {

namespace registry_fs = std::filesystem;
using RegistryJson = nlohmann::json;

inline std::string sha1Hex(const std::string &data) {
  EVP_MD_CTX *context = EVP_MD_CTX_new();
  unsigned char digest[EVP_MAX_MD_SIZE];
  unsigned int length = 0;
  EVP_DigestInit_ex(context, EVP_sha1(), nullptr);
  EVP_DigestUpdate(context, data.data(), data.size());
  EVP_DigestFinal_ex(context, digest, &length);
  EVP_MD_CTX_free(context);
  static constexpr char hex[] = "0123456789abcdef";
  std::string out;
  for (unsigned int index = 0; index < length; ++index) {
    out += hex[digest[index] >> 4];
    out += hex[digest[index] & 0xf];
  }
  return out;
}

inline std::string decodePath(const std::string &value) {
  std::string out;
  for (size_t index = 0; index < value.size(); ++index) {
    if (value[index] == '%' && index + 2 < value.size()) {
      out += static_cast<char>(std::stoi(value.substr(index + 1, 2), nullptr, 16));
      index += 2;
      continue;
    }
    out += value[index];
  }
  return out;
}

// Builds one version of the fixture package and packs it with tar.
inline void makeTarball(const registry_fs::path &root, const std::string &version) {
  const registry_fs::path package = root / "package";
  std::error_code ignored;
  registry_fs::remove_all(package, ignored);
  registry_fs::create_directories(package);
  std::ofstream(package / "package.json")
      << RegistryJson{{"name", "@fixture/registry-plugin"}, {"version", version}, {"exports", "./index.js"}}.dump();
  std::ofstream(package / "index.js") << "export const version = \"" + version + "\"\n";
  const std::string command = "cd '" + root.string() + "' && tar -czf " + version + ".tgz package";
  std::system(command.c_str());
}

class RegistryServer {
 public:
  struct State {
    std::string latest = "1.0.0";
    int audits = 0;
    int packuments = 0;
  };

  RegistryServer(asio::io_context &context, registry_fs::path tarballs)
      : acceptor_(context, asio::ip::tcp::endpoint(asio::ip::make_address("127.0.0.1"), 0)),
        tarballs_(std::move(tarballs)) {
    asio::co_spawn(context, loop(), asio::detached);
  }

  std::string origin() const {
    return "http://127.0.0.1:" + std::to_string(acceptor_.local_endpoint().port());
  }

  // Writes the .npmrc the npm cache directory for `spec` reads.
  void configure(const registry_fs::path &cache, const std::string &spec) const {
    const registry_fs::path root = cache / "npm" / lazycode::util::npm::cacheKey(spec);
    registry_fs::create_directories(root);
    std::ofstream(root / ".npmrc") << "registry=" << origin() << "\n"
                                  << "@fixture:registry=" << origin() << "\n"
                                  << "cache=" << (cache / "npm-cache").string() << "\n"
                                  << "fetch-retries=0\n"
                                  << "audit=true\n";
  }

  void close() {
    std::error_code ignored;
    acceptor_.close(ignored);
  }

  State state;

 private:
  asio::awaitable<void> loop() {
    while (true) {
      std::error_code error;
      auto socket = co_await acceptor_.async_accept(asio::redirect_error(asio::use_awaitable, error));
      if (error) co_return;
      asio::co_spawn(acceptor_.get_executor(), handle(std::move(socket)), asio::detached);
    }
  }

  RegistryJson packument() const {
    RegistryJson versions = RegistryJson::object();
    std::error_code error;
    for (const auto &entry : registry_fs::directory_iterator(tarballs_, error)) {
      if (entry.path().extension() != ".tgz") continue;
      const std::string version = entry.path().stem().string();
      std::ifstream input(entry.path(), std::ios::binary);
      std::stringstream buffer;
      buffer << input.rdbuf();
      versions[version] = {
          {"name", "@fixture/registry-plugin"},
          {"version", version},
          {"dist", {{"tarball", origin() + "/" + version + ".tgz"}, {"shasum", sha1Hex(buffer.str())}}},
      };
    }
    return {
        {"name", "@fixture/registry-plugin"},
        {"dist-tags", {{"latest", state.latest}}},
        {"versions", versions},
    };
  }

  asio::awaitable<void> handle(asio::ip::tcp::socket socket) {
    const std::string raw = co_await readRequest(socket);
    const ParsedRequest request = parseRequest(raw);
    const std::string target = decodePath(request.target);
    std::string body;
    std::string contentType = "application/json";
    if (request.target.starts_with("/-/npm/v1/security/")) {
      ++state.audits;
      body = "{}";
    } else if (target == "/@fixture/registry-plugin") {
      ++state.packuments;
      body = packument().dump();
    } else if (target.ends_with(".tgz")) {
      std::ifstream input(tarballs_ / target.substr(1), std::ios::binary);
      std::stringstream buffer;
      buffer << input.rdbuf();
      body = buffer.str();
      contentType = "application/octet-stream";
    } else {
      body = "missing";
    }
    std::string response = "HTTP/1.1 200 OK\r\n";
    response += "cache-control: public, max-age=300\r\n";
    response += "content-type: " + contentType + "\r\n";
    response += "content-length: " + std::to_string(body.size()) + "\r\n";
    response += "connection: close\r\n\r\n";
    response += body;
    std::error_code error;
    co_await asio::async_write(socket, asio::buffer(response),
                               asio::redirect_error(asio::use_awaitable, error));
    socket.close();
  }

  asio::ip::tcp::acceptor acceptor_;
  registry_fs::path tarballs_;
};

}  // namespace
