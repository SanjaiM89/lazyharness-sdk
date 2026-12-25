#include "util/codemode_zstd.hpp"

#include <zstd.h>

#include <memory>
#include <stdexcept>
#include <string>

namespace lazycode::util::codemode_zstd {

namespace {

[[noreturn]] void fail(std::string_view what, std::size_t code) {
  throw std::runtime_error(std::string("zstd ") + std::string(what) + ": " + ZSTD_getErrorName(code));
}

struct ContextFree {
  void operator()(ZSTD_CCtx *context) const { ZSTD_freeCCtx(context); }
};

struct DStreamFree {
  void operator()(ZSTD_DStream *stream) const { ZSTD_freeDStream(stream); }
};

}  // namespace

std::string compress(std::string_view bytes, int level) {
  const ZSTD_bounds bounds = ZSTD_cParam_getBounds(ZSTD_c_compressionLevel);
  if (ZSTD_isError(bounds.error)) fail("level bounds", bounds.error);
  if (level < bounds.lowerBound || level > bounds.upperBound) {
    throw std::invalid_argument("zstd compression level out of range: " + std::to_string(level));
  }

  std::unique_ptr<ZSTD_CCtx, ContextFree> context(ZSTD_createCCtx());
  if (!context) throw std::runtime_error("zstd compress: could not create context");

  std::size_t result = ZSTD_CCtx_setParameter(context.get(), ZSTD_c_compressionLevel, level);
  if (ZSTD_isError(result)) fail("compression level", result);
  result = ZSTD_CCtx_setPledgedSrcSize(context.get(), static_cast<unsigned long long>(bytes.size()));
  if (ZSTD_isError(result)) fail("pledged size", result);

  const std::size_t bound = ZSTD_compressBound(bytes.size());
  std::string out(bound, '\0');
  const std::size_t size = ZSTD_compress2(context.get(), out.data(), out.size(), bytes.data(), bytes.size());
  if (ZSTD_isError(size)) fail("compress", size);
  out.resize(size);
  return out;
}

std::string decompress(std::string_view bytes) {
  const unsigned long long contentSize = ZSTD_getFrameContentSize(bytes.data(), bytes.size());
  if (contentSize == ZSTD_CONTENTSIZE_ERROR) {
    throw std::runtime_error("zstd decompress: not a zstd frame");
  }
  if (contentSize != ZSTD_CONTENTSIZE_UNKNOWN) {
    if (contentSize > static_cast<unsigned long long>(std::string().max_size())) {
      throw std::runtime_error("zstd decompress: frame content size is too large");
    }
    std::string out(static_cast<std::size_t>(contentSize), '\0');
    const std::size_t size = ZSTD_decompress(out.data(), out.size(), bytes.data(), bytes.size());
    if (ZSTD_isError(size)) fail("decompress", size);
    if (size != contentSize) throw std::runtime_error("zstd decompress: content size mismatch");
    out.resize(size);
    return out;
  }

  // Streaming frames do not pledge a content size; grow the output as chunks
  // arrive until the frame is complete and all input is consumed.
  std::unique_ptr<ZSTD_DStream, DStreamFree> stream(ZSTD_createDStream());
  if (!stream) throw std::runtime_error("zstd decompress: could not create stream");
  std::size_t result = ZSTD_initDStream(stream.get());
  if (ZSTD_isError(result)) fail("init", result);

  ZSTD_inBuffer input{bytes.data(), bytes.size(), 0};
  std::string out;
  std::string chunk(ZSTD_DStreamOutSize(), '\0');
  std::size_t last = 1;
  while (input.pos < input.size || last != 0) {
    ZSTD_outBuffer output{chunk.data(), chunk.size(), 0};
    last = ZSTD_decompressStream(stream.get(), &output, &input);
    if (ZSTD_isError(last)) fail("decompress", last);
    out.append(chunk.data(), output.pos);
    if (output.pos == 0 && last != 0 && input.pos == input.size) {
      throw std::runtime_error("zstd decompress: truncated frame");
    }
  }
  if (last != 0) throw std::runtime_error("zstd decompress: truncated frame");
  return out;
}

}  // namespace lazycode::util::codemode_zstd
