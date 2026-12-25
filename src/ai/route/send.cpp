#include "ai/route/send.hpp"

#include <zlib.h>
#include <zstd.h>

#include <optional>
#include <string>
#include <utility>

#include "ai/protocols/shared.hpp"
#include "ai/schema/options.hpp"

namespace lazycode::ai::route::send {

namespace {

constexpr std::size_t FAST_GZIP_THRESHOLD = 2 * 1024 * 1024;

struct CompressedBody {
  std::string body;
  std::string encoding;
};

std::optional<CompressedBody> gzipBody(const std::string &text) {
  z_stream stream{};
  const int level = text.size() > FAST_GZIP_THRESHOLD ? 1 : Z_DEFAULT_COMPRESSION;
  if (deflateInit2(&stream, level, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY) != Z_OK) return std::nullopt;
  struct End {
    z_stream *stream;
    ~End() { deflateEnd(stream); }
  } end{&stream};

  const uLong bound = deflateBound(&stream, static_cast<uLong>(text.size())) + 64;
  std::string out(static_cast<std::size_t>(bound), '\0');
  stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(text.data()));
  stream.avail_in = static_cast<uInt>(text.size());
  stream.next_out = reinterpret_cast<Bytef *>(out.data());
  stream.avail_out = static_cast<uInt>(out.size());
  if (deflate(&stream, Z_FINISH) != Z_STREAM_END) return std::nullopt;
  out.resize(stream.total_out);
  return CompressedBody{std::move(out), "gzip"};
}

std::optional<CompressedBody> zstdBody(const std::string &text) {
  const std::size_t bound = ZSTD_compressBound(text.size());
  std::string out(bound, '\0');
  const std::size_t size = ZSTD_compress(out.data(), out.size(), text.data(), text.size(), ZSTD_CLEVEL_DEFAULT);
  if (ZSTD_isError(size)) return std::nullopt;
  out.resize(size);
  return CompressedBody{std::move(out), "zstd"};
}

std::optional<CompressedBody> compressBody(const std::string &text, schema::RequestEncoding encoding) {
  switch (encoding) {
    case schema::RequestEncoding::gzip: return gzipBody(text);
    case schema::RequestEncoding::zstd: return zstdBody(text);
    case schema::RequestEncoding::none: return std::nullopt;
  }
  return std::nullopt;
}

}  // namespace

lazycode::Result<BodyOverlay, schema::AIError> bodyWithOverlay(
    const Json &body, const std::optional<Json> &overlay,
    const std::function<std::string(const Json &)> &encodeBody) {
  if (!overlay.has_value()) return BodyOverlay{body, encodeBody(body)};
  if (!body.is_object()) {
    return protocols::shared::invalidRequest("http.body can only overlay JSON object request bodies");
  }
  const Json overlaid =
      schema::mergeJsonRecords({std::optional<Json>(body), std::optional<Json>(overlay)}).value_or(Json::object());
  return BodyOverlay{overlaid, encodeBody(overlaid)};
}

executor::HttpRequest jsonPost(const JsonRequestParts &parts) {
  Headers headers = parts.headers;
  headers.set("content-type", "application/json");
  executor::HttpRequest request;
  request.method = "POST";
  request.url = parts.url;
  request.body = parts.bodyText;
  if (parts.encoding && *parts.encoding != schema::RequestEncoding::none) {
    if (auto compressed = compressBody(parts.bodyText, *parts.encoding)) {
      headers.set("content-encoding", compressed->encoding);
      request.body = std::move(compressed->body);
    }
  }
  request.headers = headers.toMap();
  return request;
}

}  // namespace lazycode::ai::route::send
