#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace lazycode::server::content_headers {

// Media elements still load the bytes; a browser that opens the response as a
// page gets a sandboxed, inert document.
inline constexpr std::string_view CONTENT_SECURITY_POLICY =
    "default-src 'none'; img-src 'self'; media-src 'self'; sandbox";

struct DownloadInput {
  std::optional<std::string> path;
  std::string mime;
};

// Headers for raw file bytes: always a download, never rendered as a page on
// the server's origin.
std::map<std::string, std::string> download(const DownloadInput &input);

// RFC 6266: an ASCII filename for older clients plus the exact UTF-8 name in
// filename*.
std::string disposition(std::string_view name);

}  // namespace lazycode::server::content_headers
