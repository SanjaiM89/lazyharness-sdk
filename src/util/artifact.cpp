#include "util/artifact.hpp"

#include <map>

namespace lazycode::util {
namespace {

const std::map<std::string, std::string> &officeKinds() {
  static const std::map<std::string, std::string> kinds = {
      {"application/vnd.openxmlformats-officedocument.wordprocessingml.document", "document"},
      {"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet", "spreadsheet"},
      {"application/vnd.openxmlformats-officedocument.presentationml.presentation", "presentation"},
  };
  return kinds;
}

const std::map<std::string, std::string> &mimes() {
  static const std::map<std::string, std::string> values = {
      {"png", "image/png"},       {"jpg", "image/jpeg"},      {"jpeg", "image/jpeg"},
      {"gif", "image/gif"},       {"webp", "image/webp"},     {"avif", "image/avif"},
      {"bmp", "image/bmp"},       {"ico", "image/x-icon"},    {"tif", "image/tiff"},
      {"tiff", "image/tiff"},     {"heic", "image/heic"},     {"svg", "image/svg+xml"},
      {"mp3", "audio/mpeg"},      {"wav", "audio/wav"},       {"ogg", "audio/ogg"},
      {"oga", "audio/ogg"},       {"m4a", "audio/mp4"},       {"aac", "audio/aac"},
      {"flac", "audio/flac"},     {"opus", "audio/ogg"},      {"weba", "audio/webm"},
      {"mp4", "video/mp4"},       {"m4v", "video/mp4"},       {"webm", "video/webm"},
      {"mov", "video/quicktime"}, {"ogv", "video/ogg"},       {"mkv", "video/x-matroska"},
      {"pdf", "application/pdf"}, {"html", "text/html"},      {"htm", "text/html"},
      {"md", "text/markdown"},    {"markdown", "text/markdown"}, {"mdx", "text/markdown"},
      {"mmd", "text/vnd.mermaid"}, {"mermaid", "text/vnd.mermaid"}, {"csv", "text/csv"},
      {"tsv", "text/tab-separated-values"}, {"ttf", "font/ttf"}, {"otf", "font/otf"},
      {"woff", "font/woff"},      {"woff2", "font/woff2"},
      {"docx", "application/vnd.openxmlformats-officedocument.wordprocessingml.document"},
      {"xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"},
      {"pptx", "application/vnd.openxmlformats-officedocument.presentationml.presentation"},
  };
  return values;
}

std::string artifactExtension(std::string_view path) {
  size_t nameStart = 0;
  for (size_t index = 0; index < path.size(); index++) {
    if (path[index] == '/' || path[index] == '\\') nameStart = index + 1;
  }
  const std::string_view name = path.substr(nameStart);
  int64_t dot = -1;
  for (int64_t index = static_cast<int64_t>(name.size()) - 1; index >= 0; index--) {
    if (name[static_cast<size_t>(index)] == '.') {
      dot = index;
      break;
    }
  }
  if (dot <= 0) return "";
  std::string extension(name.substr(static_cast<size_t>(dot) + 1));
  for (char &c : extension) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return extension;
}

}  // namespace

std::string_view toString(ArtifactKind kind) {
  switch (kind) {
    case ArtifactKind::image: return "image";
    case ArtifactKind::svg: return "svg";
    case ArtifactKind::audio: return "audio";
    case ArtifactKind::video: return "video";
    case ArtifactKind::pdf: return "pdf";
    case ArtifactKind::html: return "html";
    case ArtifactKind::markdown: return "markdown";
    case ArtifactKind::mermaid: return "mermaid";
    case ArtifactKind::table: return "table";
    case ArtifactKind::font: return "font";
    case ArtifactKind::document: return "document";
    case ArtifactKind::spreadsheet: return "spreadsheet";
    case ArtifactKind::presentation: return "presentation";
    case ArtifactKind::text: return "text";
  }
  return "text";
}

std::optional<std::string> artifactMime(std::string_view path) {
  const auto found = mimes().find(artifactExtension(path));
  if (found == mimes().end()) return std::nullopt;
  return found->second;
}

ArtifactKind artifactKind(std::string_view path) {
  const auto mime = artifactMime(path);
  if (!mime) return ArtifactKind::text;
  const std::string &value = *mime;
  if (value == "image/svg+xml") return ArtifactKind::svg;
  if (value == "application/pdf") return ArtifactKind::pdf;
  if (value == "text/html") return ArtifactKind::html;
  if (value == "text/markdown") return ArtifactKind::markdown;
  if (value == "text/vnd.mermaid") return ArtifactKind::mermaid;
  if (value == "text/csv" || value == "text/tab-separated-values") return ArtifactKind::table;
  if (value.starts_with("image/")) return ArtifactKind::image;
  if (value.starts_with("audio/")) return ArtifactKind::audio;
  if (value.starts_with("font/")) return ArtifactKind::font;
  const auto office = officeKinds().find(value);
  if (office != officeKinds().end()) {
    if (office->second == "document") return ArtifactKind::document;
    if (office->second == "spreadsheet") return ArtifactKind::spreadsheet;
    return ArtifactKind::presentation;
  }
  return ArtifactKind::video;
}

}  // namespace lazycode::util
