#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "ai/media.hpp"
#include "ai/route/executor_service.hpp"
#include "ai/schema/errors.hpp"
#include "util/result.hpp"
#include "util/stream.hpp"

// Reading and writing media assets: decoding inline payloads, downloading URL
// sources through the request executor, and reading or writing files.
namespace lazycode::ai::media_io {

using Json = lazycode::schema::Json;

// Decoded payload; downloads `url` sources through `execute` and caches the
// result on the asset.
asio::awaitable<lazycode::Result<std::vector<uint8_t>, schema::AIError>> bytes(
    const media::Asset &asset, const route::executor::Execute &execute);

// Base64 payload; caches the encoded string on the asset.
asio::awaitable<lazycode::Result<std::string, schema::AIError>> base64(
    const media::Asset &asset, const route::executor::Execute &execute);

// The asset as a `data:<mediaType>;base64,` URL.
asio::awaitable<lazycode::Result<std::string, schema::AIError>> dataUrl(
    const media::Asset &asset, const route::executor::Execute &execute);

// The payload as a byte stream; `url` sources stream from the network without
// being buffered or cached.
util::Stream<std::string, schema::AIError> chunks(const media::Asset &asset,
                                                 const route::executor::Execute &execute);

// Pull `url` sources into owned bytes before the URL expires. Inline sources
// return themselves.
asio::awaitable<lazycode::Result<media::Asset, schema::AIError>> materialize(
    const media::Asset &asset, const route::executor::Execute &execute);

// Read a file and sniff its media type from magic bytes, then the extension.
asio::awaitable<lazycode::Result<media::Asset, schema::AIError>> file(
    const std::string &path, media::AssetOptions options = {});

// Stream an asset's bytes into a file without buffering `url` downloads. The
// bytes go to a temporary file next to `path` that replaces it only once the
// download finished, so a failed download leaves an existing file as it was.
asio::awaitable<lazycode::Result<void, schema::AIError>> write(
    const media::Asset &asset, const std::string &path, const route::executor::Execute &execute);

}  // namespace lazycode::ai::media_io
