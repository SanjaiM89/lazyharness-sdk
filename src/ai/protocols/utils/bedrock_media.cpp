#include "ai/protocols/utils/bedrock_media.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "ai/protocols/shared.hpp"
#include "ai/utils/json.hpp"
#include "util/base64.hpp"

namespace lazycode::ai::protocols::utils::bedrock_media {

namespace {

using lazycode::schema::Json;

const char ROUTE[] = "Bedrock Converse";

const std::map<std::string, std::string> &imageFormats() {
  static const std::map<std::string, std::string> formats = {
      {"image/png", "png"},  {"image/jpeg", "jpeg"}, {"image/jpg", "jpeg"},
      {"image/gif", "gif"},  {"image/webp", "webp"},
  };
  return formats;
}

const std::map<std::string, std::string> &audioFormats() {
  static const std::map<std::string, std::string> formats = {
      // Voxtral accepts MP3 as "mp3" but rejects Converse's "mpeg" format.
      {"audio/mpeg", "mp3"},      {"audio/mp3", "mp3"},       {"audio/wav", "wav"},
      {"audio/x-wav", "wav"},     {"audio/wave", "wav"},      {"audio/vnd.wave", "wav"},
      {"audio/opus", "opus"},     {"audio/aac", "aac"},       {"audio/x-aac", "x-aac"},
      {"audio/flac", "flac"},     {"audio/x-flac", "flac"},   {"audio/mp4", "mp4"},
      {"audio/ogg", "ogg"},       {"audio/mkv", "mkv"},       {"audio/mka", "mka"},
      {"audio/x-matroska", "mka"}, {"audio/m4a", "m4a"},      {"audio/x-m4a", "m4a"},
      {"audio/mpga", "mpga"},     {"audio/pcm", "pcm"},       {"audio/webm", "webm"},
  };
  return formats;
}

const std::map<std::string, std::string> &videoFormats() {
  static const std::map<std::string, std::string> formats = {
      {"video/x-matroska", "mkv"}, {"video/quicktime", "mov"}, {"video/mp4", "mp4"},
      {"video/webm", "webm"},      {"video/x-flv", "flv"},     {"video/mpeg", "mpeg"},
      {"video/mpg", "mpg"},        {"video/x-ms-wmv", "wmv"},  {"video/3gpp", "three_gp"},
  };
  return formats;
}

const std::map<std::string, std::string> &documentFormats() {
  static const std::map<std::string, std::string> formats = {
      {"application/pdf", "pdf"},
      {"text/csv", "csv"},
      {"application/msword", "doc"},
      {"application/vnd.openxmlformats-officedocument.wordprocessingml.document", "docx"},
      {"application/vnd.ms-excel", "xls"},
      {"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet", "xlsx"},
      {"text/html", "html"},
      {"text/plain", "txt"},
      {"text/markdown", "md"},
  };
  return formats;
}

std::string asciiLower(std::string value) {
  for (char &character : value) {
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
  }
  return value;
}

bool jsSpace(char value) {
  return value == ' ' || value == '\t' || value == '\n' || value == '\v' || value == '\f' || value == '\r';
}

std::string trim(const std::string &value) {
  size_t start = 0;
  while (start < value.size() && jsSpace(value[start])) ++start;
  size_t end = value.size();
  while (end > start && jsSpace(value[end - 1])) --end;
  return value.substr(start, end - start);
}

std::string trimEnd(std::string value) {
  while (!value.empty() && jsSpace(value.back())) value.pop_back();
  return value;
}

bool documentLabelCharacter(char character) {
  const auto byte = static_cast<unsigned char>(character);
  return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9') ||
         character == ' ' || character == '(' || character == ')' || character == '[' || character == ']' ||
         character == '-';
}

std::string documentName(const std::optional<std::string> &filename, std::set<std::string> &names) {
  std::string base = filename.value_or("");
  if (const auto dot = base.rfind('.'); dot != std::string::npos) base.resize(dot);

  std::string replaced;
  replaced.reserve(base.size());
  for (const char character : base) replaced.push_back(documentLabelCharacter(character) ? character : ' ');

  std::string collapsed;
  collapsed.reserve(replaced.size());
  for (const char character : replaced) {
    if (character == ' ' && !collapsed.empty() && collapsed.back() == ' ') continue;
    collapsed.push_back(character);
  }
  const std::string trimmed = trim(collapsed);
  const std::string limited = trimmed.size() > 200 ? trimmed.substr(0, 200) : trimmed;
  const std::string cleaned = trim(limited);
  static const std::string fallback = "document";
  const std::string &canonical = cleaned.empty() ? fallback : cleaned;

  std::string name = canonical;
  for (long long index = 2; names.contains(name); ++index) {
    const std::string suffix = " " + std::to_string(index);
    const size_t limit = suffix.size() >= 200 ? 0 : 200 - suffix.size();
    const std::string prefix = trimEnd(canonical.substr(0, limit));
    name = prefix + suffix;
  }
  names.insert(name);
  return name;
}

lazycode::Result<std::string, schema::AIError> mediaBase64(const schema::MediaPart &part) {
  using Outcome = lazycode::Result<std::string, schema::AIError>;
  const auto inlineMedia = shared::requireInlineMedia(ROUTE, part.media);
  if (!inlineMedia) return Outcome::err(inlineMedia.error());
  try {
    const auto bytes = lazycode::util::base64ToBytes(inlineMedia.value().base64);
    return Outcome::ok(lazycode::util::bytesToBase64(bytes));
  } catch (const std::invalid_argument &error) {
    return Outcome::err(shared::invalidRequest("Bedrock Converse media data must be valid base64",
                                               schema::Defect{"Error", error.what(), std::nullopt}));
  }
}

lazycode::Result<Json, schema::AIError> mediaSource(const schema::MediaPart &part) {
  using Outcome = lazycode::Result<Json, schema::AIError>;
  const auto uri = shared::mediaUrl(part.media);
  if (uri && uri->starts_with("s3://")) {
    return Outcome::ok(Json{{"s3Location", Json{{"uri", *uri}}}});
  }
  auto bytes = mediaBase64(part);
  if (!bytes) return Outcome::err(bytes.error());
  return Outcome::ok(Json{{"bytes", bytes.value()}});
}

}  // namespace

lazycode::Result<std::vector<Json>, schema::AIError> lower(const schema::MediaPart &part,
                                                           std::set<std::string> &documentNames) {
  using Outcome = lazycode::Result<std::vector<Json>, schema::AIError>;
  const std::string mime = asciiLower(part.media.mediaType);

  if (const auto imageFormat = imageFormats().find(mime); imageFormat != imageFormats().end()) {
    auto bytes = mediaBase64(part);
    if (!bytes) return Outcome::err(bytes.error());
    Json block = Json{{"image", Json{{"format", imageFormat->second},
                                     {"source", Json{{"bytes", bytes.value()}}}}}};
    return Outcome::ok(std::vector<Json>{std::move(block)});
  }
  if (mime.starts_with("image/")) {
    return Outcome::err(
        shared::invalidRequest("Bedrock Converse does not support image media type " + part.media.mediaType));
  }

  const auto baseMime = [&mime]() {
    const auto semicolon = mime.find(';');
    return trim(semicolon == std::string::npos ? mime : mime.substr(0, semicolon));
  };

  if (const auto audioFormat = audioFormats().find(baseMime()); audioFormat != audioFormats().end()) {
    auto source = mediaSource(part);
    if (!source) return Outcome::err(source.error());
    Json block = Json{{"audio", Json{{"format", audioFormat->second}, {"source", std::move(source.value())}}}};
    return Outcome::ok(std::vector<Json>{std::move(block)});
  }

  if (const auto videoFormat = videoFormats().find(mime); videoFormat != videoFormats().end()) {
    auto source = mediaSource(part);
    if (!source) return Outcome::err(source.error());
    Json block = Json{{"video", Json{{"format", videoFormat->second}, {"source", std::move(source.value())}}}};
    return Outcome::ok(std::vector<Json>{std::move(block)});
  }

  if (const auto documentFormat = documentFormats().find(mime); documentFormat != documentFormats().end()) {
    const std::string name = documentName(part.filename, documentNames);
    auto bytes = mediaBase64(part);
    if (!bytes) return Outcome::err(bytes.error());
    Json block = Json{{"document", Json{{"format", documentFormat->second},
                                        {"name", name},
                                        {"source", Json{{"bytes", bytes.value()}}}}}};
    if (part.filename && *part.filename != name) {
      const std::string message = "Attached file " +
                                  lazycode::ai::utils::json::encodeJson(Json(*part.filename)) +
                                  " has document label " + lazycode::ai::utils::json::encodeJson(Json(name)) + ".";
      return Outcome::ok(std::vector<Json>{Json{{"text", message}}, std::move(block)});
    }
    return Outcome::ok(std::vector<Json>{std::move(block)});
  }

  return Outcome::err(
      shared::invalidRequest("Bedrock Converse does not support media type " + part.media.mediaType));
}

}  // namespace lazycode::ai::protocols::utils::bedrock_media
