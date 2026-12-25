#pragma once

#include <asio.hpp>

#include <functional>
#include <optional>
#include <string>

#include "ai/route/executor_service.hpp"
#include "ai/schema/errors.hpp"
#include "util/result.hpp"

// The media route contract: identities, the text reader and the shared
// failure helpers media protocols build their errors with.
namespace lazycode::ai::route::media_protocol {

// One generate call or one streamed call. Media protocols share the wire
// chunk shape between the two; only framing differs.
enum class Mode { generate, stream };

struct Identity {
  std::string id;
  std::string name;
  std::string provider;
  // The failure for a request the protocol cannot render.
  std::function<schema::AIError(const std::string &operation, const std::string &message)> unsupported;
};

Identity identity(std::string id, std::string name, std::string provider);

// A response body read as text, with the HTTP context and provider code kept
// for every downstream error.
struct TextOutput {
  std::string body;
  schema::HttpContext http;
  std::optional<std::string> code;
  // `InvalidOutput` naming this protocol's route, with the body and HTTP
  // context attached.
  std::function<schema::AIError(const std::string &message, std::optional<schema::Defect> cause)> invalid;
};

// Reads the response body as text, failing with the read error.
asio::awaitable<lazycode::Result<TextOutput, schema::AIError>> text(const Identity &identity,
                                                                     executor::HttpResponse &response);

}  // namespace lazycode::ai::route::media_protocol
