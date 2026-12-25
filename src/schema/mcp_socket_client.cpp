#include "schema/mcp_socket_client.hpp"

#include <cmath>
#include <exception>
#include <utility>

namespace lazycode::schema::mcp_socket_client {
namespace {

const Json *member(const Json &object, const char *key) {
  const auto found = object.find(key);
  return found == object.end() ? nullptr : &*found;
}

bool isRequestId(const Json &value) {
  if (value.is_string()) return true;
  if (value.is_number_integer() || value.is_number_unsigned()) return true;
  if (value.is_number_float()) {
    const double number = value.get<double>();
    return std::isfinite(number) && number == std::floor(number);
  }
  return false;
}

bool isIntegralNumber(const Json &value) {
  if (value.is_number_integer() || value.is_number_unsigned()) return true;
  if (value.is_number_float()) {
    const double number = value.get<double>();
    return std::isfinite(number) && number == std::floor(number);
  }
  return false;
}

std::string validateMessage(const Json &message) {
  if (!message.is_object()) return "message must be an object";
  const Json *jsonrpc = member(message, "jsonrpc");
  if (!jsonrpc || !jsonrpc->is_string() || jsonrpc->get<std::string>() != "2.0") {
    return "jsonrpc must be \"2.0\"";
  }

  const Json *method = member(message, "method");
  if (method) {
    if (!method->is_string()) return "method must be a string";
    if (const Json *id = member(message, "id"); id && !isRequestId(*id)) {
      return "id must be a string or integer";
    }
    if (const Json *params = member(message, "params"); params && !params->is_object()) {
      return "params must be an object";
    }
    return {};
  }

  const Json *id = member(message, "id");
  if (!id) return "missing id";
  if (!isRequestId(*id)) return "id must be a string or integer";

  const Json *result = member(message, "result");
  if (result && result->is_object()) return {};

  const Json *error = member(message, "error");
  if (!error || !error->is_object()) return "expected an MCP request, notification, or response";
  const Json *code = member(*error, "code");
  if (!code || !isIntegralNumber(*code)) return "error.code must be an integer";
  const Json *text = member(*error, "message");
  if (!text || !text->is_string()) return "error.message must be a string";
  return {};
}

}  // namespace

Result<Json, std::string> parseJsonRpcMessage(const std::string &text) {
  Json message = Json::parse(text, nullptr, false);
  if (message.is_discarded()) return Result<Json, std::string>::err("invalid JSON");
  if (std::string problem = validateMessage(message); !problem.empty()) {
    return Result<Json, std::string>::err(std::move(problem));
  }
  return Result<Json, std::string>::ok(std::move(message));
}

SocketTransport::SocketTransport(Socket socket, Parser parser)
    : socket_(std::move(socket)), parser_(std::move(parser)) {
  if (!parser_) parser_ = parseJsonRpcMessage;
}

void SocketTransport::finish() {
  if (phase_ == Phase::closed) return;
  phase_ = Phase::closed;
  pending_.clear();
  if (auto handler = onclose) handler();
}

void SocketTransport::receive(const std::string &text) {
  Result<Json, std::string> parsed = Result<Json, std::string>::err("unknown parser failure");
  try {
    parsed = parser_(text);
  } catch (const std::exception &failure) {
    parsed = Result<Json, std::string>::err(std::string(failure.what()));
  } catch (...) {
    parsed = Result<Json, std::string>::err("unknown error");
  }
  if (!parsed) {
    Error error{"Invalid MCP socket frame", std::move(parsed).error()};
    if (auto handler = onerror) handler(error);
    return;
  }
  if (auto handler = onmessage) handler(parsed.value());
}

Result<void, Error> SocketTransport::start() {
  if (phase_ == Phase::closed) {
    return Result<void, Error>::err(Error{"Not connected", std::nullopt});
  }
  if (phase_ == Phase::open) {
    return Result<void, Error>::err(Error{"Socket transport already started", std::nullopt});
  }
  phase_ = Phase::open;
  while (phase_ == Phase::open && !pending_.empty()) {
    std::string text = std::move(pending_.front());
    pending_.pop_front();
    receive(text);
  }
  return Result<void, Error>::ok();
}

Result<void, Error> SocketTransport::send(const Json &message) {
  if (phase_ != Phase::open) {
    return Result<void, Error>::err(Error{"Not connected", std::nullopt});
  }
  try {
    socket_.send(message.dump());
  } catch (const std::exception &failure) {
    return Result<void, Error>::err(Error{failure.what(), std::nullopt});
  } catch (...) {
    return Result<void, Error>::err(Error{"unknown error", std::nullopt});
  }
  return Result<void, Error>::ok();
}

Result<void, Error> SocketTransport::close() {
  if (phase_ == Phase::closed) return Result<void, Error>::ok();
  std::optional<Error> failure;
  try {
    socket_.close(1000, std::nullopt);
  } catch (const std::exception &error) {
    failure = Error{error.what(), std::nullopt};
  } catch (...) {
    failure = Error{"unknown error", std::nullopt};
  }
  finish();
  if (failure) return Result<void, Error>::err(std::move(*failure));
  return Result<void, Error>::ok();
}

void SocketTransport::deliver(const std::string &text) {
  if (phase_ == Phase::closed) return;
  // Keep FIFO order when a frame arrives re-entrantly while start() is still
  // flushing.
  if (phase_ == Phase::ready || !pending_.empty()) {
    pending_.push_back(text);
    return;
  }
  receive(text);
}

void SocketTransport::ended() { finish(); }

SocketTransport make(Socket socket, Parser parser) {
  return SocketTransport(std::move(socket), std::move(parser));
}

}  // namespace lazycode::schema::mcp_socket_client
