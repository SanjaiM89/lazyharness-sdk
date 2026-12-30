#include "schema/image.hpp"

#include <algorithm>
#include <cctype>
#include <exception>
#include <set>
#include <string_view>

#include "util/base64.hpp"

namespace lazycode::schema::image {

namespace {

state::Interface<Limits, Editor>::Options stateOptions() {
  state::Interface<Limits, Editor>::Options options;
  options.name = "image";
  options.initial = [] { return Limits{}; };
  options.editor = [](Limits &limits) { return Editor(limits); };
  return options;
}

std::string lowerAscii(std::string value) {
  for (char &character : value) {
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
  }
  return value;
}

Error sizeError(const std::string &resource, std::int64_t bytes, const Limits &limits) {
  Error error;
  error.kind = ErrorKind::Size;
  error.resource = resource;
  error.width = 0;
  error.height = 0;
  error.bytes = bytes;
  error.maxWidth = limits.maxWidth;
  error.maxHeight = limits.maxHeight;
  error.maxBytes = limits.maxBase64Bytes;
  return error;
}

Error fallbackError(const std::string &resource, std::int64_t encodedBytes, const Limits &limits) {
  if (encodedBytes > limits.maxBase64Bytes) return sizeError(resource, encodedBytes, limits);
  Error error;
  error.kind = ErrorKind::ResizerUnavailable;
  error.resource = resource;
  return error;
}

bool isAllowedOutputMime(const std::string &mime) {
  static const std::set<std::string> allowed{"image/png", "image/jpeg", "image/gif", "image/webp"};
  return allowed.contains(mime);
}

std::string exceptionMessage(const std::exception_ptr &cause) {
  try {
    if (cause) std::rethrow_exception(cause);
  } catch (const std::exception &error) {
    return error.what();
  } catch (...) {
    return "unknown";
  }
  return "unknown";
}

std::int64_t base64Length(std::size_t byteCount) {
  return static_cast<std::int64_t>((byteCount + 2) / 3 * 4);
}

}  // namespace

void Editor::configure(const LimitsUpdate &update) {
  if (update.autoResize) limits_->autoResize = *update.autoResize;
  if (update.maxWidth) limits_->maxWidth = *update.maxWidth;
  if (update.maxHeight) limits_->maxHeight = *update.maxHeight;
  if (update.maxBase64Bytes) limits_->maxBase64Bytes = *update.maxBase64Bytes;
}

std::string Error::message() const {
  if (kind == ErrorKind::Decode) return "Image could not be decoded: " + resource;
  if (kind == ErrorKind::ResizerUnavailable) return "Image.ResizerUnavailableError";
  if (width <= 0 || height <= 0) {
    return "Image " + resource + " has base64 size " + std::to_string(bytes) + ", exceeding configured limit " +
           std::to_string(maxBytes) + " bytes";
  }
  return "Image " + resource + " is " + std::to_string(width) + "x" + std::to_string(height) +
         " with base64 size " + std::to_string(bytes) + ", exceeding configured limits " +
         std::to_string(maxWidth) + "x" + std::to_string(maxHeight) + "/" + std::to_string(maxBytes) + " bytes";
}

Service::Service(Resizer resizer, LogWarning warning)
    : state_(state::create<Limits, Editor>(stateOptions())),
      resizer_(std::move(resizer)),
      warning_(std::move(warning)) {}

state::Registration Service::transform(const std::function<void(Editor &)> &update, state::Registration *out) {
  return state_.transform(update, out);
}

void Service::reload() { state_.reload(); }

Result<Content, Error> Service::normalize(const std::string &resource, const Content &content) const {
  const Limits limits = *state_.get();
  const std::int64_t contentBytes = static_cast<std::int64_t>(content.content.size());
  if (!limits.autoResize) {
    if (contentBytes > limits.maxBase64Bytes) {
      return Result<Content, Error>::err(sizeError(resource, contentBytes, limits));
    }
    return Result<Content, Error>::ok(content);
  }

  std::vector<std::uint8_t> bytes;
  try {
    bytes = util::base64ToBytes(content.content);
  } catch (const std::invalid_argument &) {
    Error error;
    error.kind = ErrorKind::Decode;
    error.resource = resource;
    return Result<Content, Error>::err(std::move(error));
  }
  if (bytes.empty()) {
    Error error;
    error.kind = ErrorKind::Decode;
    error.resource = resource;
    return Result<Content, Error>::err(std::move(error));
  }

  if (!resizer_) {
    return Result<Content, Error>::err(fallbackError(resource, contentBytes, limits));
  }

  std::optional<ResizerOutput> result;
  try {
    result = resizer_(ResizerInput{std::move(bytes), content.mime, limits});
  } catch (...) {
    if (warning_) warning_("image.resizer_failed", LogFields{{"resource", resource},
                                                             {"error", exceptionMessage(std::current_exception())}});
    return Result<Content, Error>::err(fallbackError(resource, contentBytes, limits));
  }

  if (!result) {
    if (contentBytes > limits.maxBase64Bytes) {
      return Result<Content, Error>::err(sizeError(resource, contentBytes, limits));
    }
    return Result<Content, Error>::ok(content);
  }

  const std::string mime = lowerAscii(result->mime);
  if (result->bytes.empty() || !isAllowedOutputMime(mime)) {
    if (warning_) {
      warning_("image.resizer_invalid_output",
               LogFields{{"resource", resource},
                         {"mime", result->mime},
                         {"bytes", std::to_string(result->bytes.size())}});
    }
    return Result<Content, Error>::err(fallbackError(resource, contentBytes, limits));
  }

  const std::int64_t encodedBytes = base64Length(result->bytes.size());
  if (encodedBytes > limits.maxBase64Bytes) {
    return Result<Content, Error>::err(sizeError(resource, encodedBytes, limits));
  }

  Content output = content;
  output.content = util::bytesToBase64(result->bytes);
  output.encoding = "base64";
  output.mime = mime;
  return Result<Content, Error>::ok(std::move(output));
}

}  // namespace lazycode::schema::image
