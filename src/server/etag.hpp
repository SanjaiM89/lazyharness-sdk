#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace lazycode::server::etag {

// Largest buffered body that receives an ETag.
inline constexpr std::size_t MAX_ETAG_BYTES = 2 * 1024 * 1024;

// Path part of a request URL, without origin, query or fragment.
std::string requestPathname(std::string_view url);

// Whether a response content type is JSON (application/json or *+json),
// ignoring parameters and case.
bool isJsonContentType(const std::optional<std::string> &contentType);

// Removes leading/trailing whitespace and a weak validator prefix.
std::string stripWeak(std::string_view tag);

// RFC 9110 weak comparison against an If-None-Match header value.
bool matchesIfNoneMatch(const std::optional<std::string> &header, std::string_view etag);

// Vary value with the catalog headers present once, preserving existing tokens.
std::string mergeVary(const std::optional<std::string> &existing);

// Weak ETag: W/"<sha256-base64url>".
std::string etagFor(std::span<const uint8_t> bytes);

struct Request {
  std::string method;
  std::string url;
  std::optional<std::string> ifNoneMatch;
};

struct Response {
  int status = 200;
  std::optional<std::string> etag;
  std::optional<std::string> contentEncoding;
  std::optional<std::string> cacheControl;
  std::optional<std::string> vary;
  // Resolved content type: header content-type, else the body's content type.
  std::optional<std::string> contentType;
  std::optional<std::size_t> contentLength;

  enum class Body { empty, buffered, streaming };
  Body body = Body::empty;
  std::span<const uint8_t> bytes;
};

struct Applied {
  // True when If-None-Match matches and the response becomes an empty 304.
  bool notModified = false;
  std::string etag;
  std::string cacheControl;
  std::string vary;
};

// Decides whether a catalog response receives weak ETag and cache headers.
// Nothing means the response passes through unchanged.
std::optional<Applied> apply(const Request &request, const Response &response);

}  // namespace lazycode::server::etag
