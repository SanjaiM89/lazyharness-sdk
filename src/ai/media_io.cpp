#include "ai/media_io.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ai/route/executor.hpp"
#include "ai/utils/media_type.hpp"
#include "util/base64.hpp"

namespace lazycode::ai::media_io {

namespace {

using ByteResult = lazycode::Result<std::vector<uint8_t>, schema::AIError>;
using StringResult = lazycode::Result<std::string, schema::AIError>;
using AssetResult = lazycode::Result<media::Asset, schema::AIError>;
using VoidResult = lazycode::Result<void, schema::AIError>;
using ResponseResult = lazycode::Result<route::executor::HttpResponse, schema::AIError>;

schema::AIError invalid(const std::string &message) {
  schema::InvalidRequest reason;
  reason.message = message;
  return schema::AIError{reason, std::nullopt};
}

std::string lowercase(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return value;
}

// `scheme://authority`, with default ports omitted so equivalent origins match.
std::optional<std::string> originOf(const std::string &url) {
  const std::size_t schemeEnd = url.find("://");
  if (schemeEnd == std::string::npos) return std::nullopt;
  const std::string scheme = lowercase(url.substr(0, schemeEnd));
  if (scheme != "http" && scheme != "https") return std::nullopt;
  const std::size_t authorityStart = schemeEnd + 3;
  const std::size_t authorityEnd = url.find_first_of("/?#", authorityStart);
  std::string authority =
      url.substr(authorityStart, authorityEnd == std::string::npos ? std::string::npos
                                                                   : authorityEnd - authorityStart);
  if (authority.empty()) return std::nullopt;
  authority = lowercase(authority);
  if (const std::size_t at = authority.rfind('@'); at != std::string::npos) authority = authority.substr(at + 1);
  const std::string defaultPort = scheme == "https" ? ":443" : ":80";
  if (authority.size() > defaultPort.size() &&
      authority.ends_with(defaultPort) && authority.front() != '[') {
    authority.resize(authority.size() - defaultPort.size());
  } else if (authority.starts_with("[")) {
    const std::size_t close = authority.find(']');
    if (close != std::string::npos && authority.substr(close + 1) == defaultPort)
      authority.resize(close + 1);
  }
  return scheme + "://" + authority;
}

std::string originPart(const std::string &url) {
  const std::size_t schemeEnd = url.find("://");
  if (schemeEnd == std::string::npos) return {};
  const std::size_t authorityStart = schemeEnd + 3;
  const std::size_t authorityEnd = url.find_first_of("/?#", authorityStart);
  return url.substr(0, authorityEnd == std::string::npos ? url.size() : authorityEnd);
}

std::optional<std::string> resolveLocation(const std::string &current, const std::string &location) {
  if (location.rfind("http://", 0) == 0 || location.rfind("https://", 0) == 0) return location;
  if (location.rfind("//", 0) == 0) {
    const std::size_t schemeEnd = current.find("://");
    if (schemeEnd == std::string::npos) return std::nullopt;
    return current.substr(0, schemeEnd + 1) + location;
  }
  const std::string origin = originPart(current);
  if (origin.empty()) return std::nullopt;
  if (!location.empty() && location.front() == '/') return origin + location;
  const std::size_t slash = current.find_last_of('/');
  const std::size_t authorityEnd = current.find("://");
  if (slash == std::string::npos || (authorityEnd != std::string::npos && slash < authorityEnd + 3)) {
    return origin + "/" + location;
  }
  return current.substr(0, slash + 1) + location;
}

std::map<std::string, std::string> downloadHeaders(const media::Asset &asset) {
  std::map<std::string, std::string> headers;
  if (asset.state().headers) {
    for (const auto &[name, value] : *asset.state().headers) headers[lowercase(name)] = value;
  }
  return headers;
}

bool isRedirect(int status) {
  return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}

constexpr int MAX_DOWNLOAD_REDIRECTS = 10;

asio::awaitable<ResponseResult> downloadOnce(const std::string &url,
                                             std::map<std::string, std::string> headers,
                                             const route::executor::Execute &execute) {
  route::executor::HttpRequest request;
  request.method = "GET";
  request.url = url;
  request.headers = std::move(headers);
  co_return co_await execute(request, route::executor::HttpMiddleware{}, route::executor::ExecuteOptions{});
}

asio::awaitable<ResponseResult> download(const media::Asset &asset, const route::executor::Execute &execute) {
  const auto *source = std::get_if<media::UrlSource>(&asset.source);
  if (source == nullptr) co_return ResponseResult::err(invalid("Media asset is not a URL source"));
  const std::string url = source->url;
  const std::optional<std::string> origin = originOf(url);
  const std::map<std::string, std::string> withHeaders = downloadHeaders(asset);
  const bool hasHeaders = asset.state().headers.has_value() && !withHeaders.empty();

  std::string current = url;
  for (int redirects = 0;; ++redirects) {
    // Download headers belong to the asset's origin and never travel to a
    // redirect target on another origin.
    const bool sameOrigin = hasHeaders && originOf(current) == origin;
    auto response = co_await downloadOnce(current, sameOrigin ? withHeaders : std::map<std::string, std::string>{},
                                          execute);
    if (!response) co_return ResponseResult::err(std::move(response).error());
    route::executor::HttpResponse value = std::move(response).value();
    if (isRedirect(value.status)) {
      const auto found = value.headers.find("location");
      if (found != value.headers.end()) {
        if (redirects == MAX_DOWNLOAD_REDIRECTS) {
          co_return ResponseResult::err(
              invalid("Media download from " + url + " exceeded " +
                      std::to_string(MAX_DOWNLOAD_REDIRECTS) + " redirects"));
        }
        const auto next = resolveLocation(current, found->second);
        if (!next) {
          co_return ResponseResult::err(
              invalid("Media download from " + url + " redirected to invalid location " + found->second));
        }
        current = *next;
        continue;
      }
    }
    if (value.status >= 400) {
      co_return ResponseResult::err(co_await route::executor::failedResponse(value));
    }
    co_return ResponseResult::ok(std::move(value));
  }
}

}  // namespace

asio::awaitable<ByteResult> bytes(const media::Asset &asset, const route::executor::Execute &execute) {
  if (const auto *raw = std::get_if<media::BytesSource>(&asset.source)) {
    co_return ByteResult::ok(raw->data);
  }
  auto &state = asset.state();
  if (state.bytes.has_value()) co_return ByteResult::ok(*state.bytes);
  if (const auto *providerRef = std::get_if<media::RefSource>(&asset.source)) {
    co_return ByteResult::err(
        invalid("Cannot materialize provider ref " + providerRef->provider + ":" + providerRef->id));
  }
  if (const auto *declared = std::get_if<media::Base64Source>(&asset.source)) {
    try {
      auto decoded = lazycode::util::base64ToBytes(declared->data);
      state.bytes = decoded;
      co_return ByteResult::ok(std::move(decoded));
    } catch (...) {
      co_return ByteResult::err(invalid("Media asset contains invalid base64 data"));
    }
  }
  if (!std::holds_alternative<media::UrlSource>(asset.source)) {
    co_return ByteResult::err(invalid("Media asset has no readable payload"));
  }
  auto response = co_await download(asset, execute);
  if (!response) co_return ByteResult::err(std::move(response).error());
  auto data = co_await route::executor::responseBytes(response.value());
  if (!data) co_return ByteResult::err(std::move(data).error());
  std::vector<uint8_t> out(data.value().begin(), data.value().end());
  state.bytes = out;
  co_return ByteResult::ok(std::move(out));
}

asio::awaitable<StringResult> base64(const media::Asset &asset, const route::executor::Execute &execute) {
  if (const auto *declared = std::get_if<media::Base64Source>(&asset.source)) {
    co_return StringResult::ok(declared->data);
  }
  auto &state = asset.state();
  if (state.base64.has_value()) co_return StringResult::ok(*state.base64);
  auto data = co_await bytes(asset, execute);
  if (!data) co_return StringResult::err(std::move(data).error());
  std::string encoded = lazycode::util::bytesToBase64(data.value());
  state.base64 = encoded;
  co_return StringResult::ok(std::move(encoded));
}

asio::awaitable<StringResult> dataUrl(const media::Asset &asset, const route::executor::Execute &execute) {
  auto encoded = co_await base64(asset, execute);
  if (!encoded) co_return StringResult::err(std::move(encoded).error());
  co_return StringResult::ok("data:" + asset.mediaType + ";base64," + encoded.value());
}

util::Stream<std::string, schema::AIError> chunks(const media::Asset &asset,
                                                 const route::executor::Execute &execute) {
  using Item = util::Stream<std::string, schema::AIError>::Item;
  const bool isUrl = std::holds_alternative<media::UrlSource>(asset.source);
  if (!isUrl || asset.state().bytes.has_value()) {
    auto started = std::make_shared<bool>(false);
    return util::Stream<std::string, schema::AIError>(
        [asset, execute, started]() mutable -> asio::awaitable<Item> {
          if (*started) co_return Item::ok(std::nullopt);
          *started = true;
          auto data = co_await bytes(asset, execute);
          if (!data) co_return Item::err(std::move(data).error());
          std::string out(data.value().begin(), data.value().end());
          co_return Item::ok(std::move(out));
        });
  }
  struct State {
    media::Asset asset;
    route::executor::Execute execute;
    std::optional<util::Stream<std::string, schema::AIError>> response;
    bool initialized = false;
  };
  auto state = std::make_shared<State>(State{asset, execute, std::nullopt, false});
  return util::Stream<std::string, schema::AIError>(
      [state]() mutable -> asio::awaitable<Item> {
        if (!state->initialized) {
          state->initialized = true;
          auto response = co_await download(state->asset, state->execute);
          if (!response) co_return Item::err(std::move(response).error());
          state->response = std::move(response).value().stream;
        }
        if (!state->response) co_return Item::ok(std::nullopt);
        auto item = co_await state->response->next();
        if (!item) co_return Item::err(std::move(item).error());
        if (!item->has_value()) co_return Item::ok(std::nullopt);
        co_return Item::ok(std::move(**item));
      });
}

asio::awaitable<AssetResult> materialize(const media::Asset &asset, const route::executor::Execute &execute) {
  if (std::holds_alternative<media::BytesSource>(asset.source) ||
      std::holds_alternative<media::Base64Source>(asset.source)) {
    co_return AssetResult::ok(asset);
  }
  auto data = co_await bytes(asset, execute);
  if (!data) co_return AssetResult::err(std::move(data).error());
  media::AssetOptions options;
  options.info = asset.info;
  options.native = asset.native;
  co_return AssetResult::ok(media::bytes(data.value(), media::mediaTypeOf(asset.source), options));
}

asio::awaitable<AssetResult> file(const std::string &path, media::AssetOptions options) {
  std::ifstream input(path, std::ios::binary);
  if (!input) co_return AssetResult::err(invalid("Failed to read media file " + path));
  std::vector<uint8_t> data((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
  if (input.bad()) co_return AssetResult::err(invalid("Failed to read media file " + path));
  co_return AssetResult::ok(media::bytes(data, utils::media_type::fileMediaType(data, path), options));
}

asio::awaitable<VoidResult> write(const media::Asset &asset, const std::string &path,
                                  const route::executor::Execute &execute) {
  static std::atomic<unsigned long long> counter{0};
  const std::string temporary =
      path + "." + std::to_string(counter.fetch_add(1, std::memory_order_relaxed)) + ".tmp";
  {
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output) co_return VoidResult::err(invalid("Failed to write media file " + path));
    auto stream = chunks(asset, execute);
    while (true) {
      auto item = co_await stream.next();
      if (!item) {
        output.close();
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        co_return VoidResult::err(std::move(item).error());
      }
      if (!item->has_value()) break;
      const std::string &chunk = **item;
      output.write(chunk.data(), static_cast<std::streamsize>(chunk.size()));
      if (!output) {
        output.close();
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        co_return VoidResult::err(invalid("Failed to write media file " + path));
      }
    }
    output.close();
    if (!output) {
      std::error_code ignored;
      std::filesystem::remove(temporary, ignored);
      co_return VoidResult::err(invalid("Failed to write media file " + path));
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error) {
    std::error_code ignored;
    std::filesystem::remove(temporary, ignored);
    co_return VoidResult::err(invalid("Failed to write media file " + path));
  }
  co_return VoidResult::ok();
}

}  // namespace lazycode::ai::media_io
