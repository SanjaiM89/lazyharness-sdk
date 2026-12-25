#pragma once

#include <deque>
#include <functional>
#include <optional>
#include <string>

#include "schema/codec.hpp"
#include "util/result.hpp"

namespace lazycode::schema::mcp_socket_client {

struct Error {
  std::string message;
  std::optional<std::string> cause;

  bool operator==(const Error &) const = default;
};

// The side of an incoming WebSocket the transport writes to.
struct Socket {
  std::function<void(const std::string &)> send;
  std::function<void(std::optional<int>, std::optional<std::string>)> close;
};

// Parses one text frame into a JSON-RPC message, or reports why it is invalid.
using Parser = std::function<Result<Json, std::string>(const std::string &)>;

// Baseline JSON-RPC 2.0 envelope validation used when no MCP SDK parser is
// injected: request, notification, result response, or error response.
Result<Json, std::string> parseJsonRpcMessage(const std::string &text);

// MCP client transport over a WebSocket a client app opened to the server.
// Frames are one JSON-RPC message per text frame; frames before start() are
// buffered and delivered in arrival order. close() closes the socket with
// 1000 and every close path fires onclose once.
class SocketTransport {
 public:
  using MessageHandler = std::function<void(const Json &)>;
  using ErrorHandler = std::function<void(const Error &)>;
  using CloseHandler = std::function<void()>;

  MessageHandler onmessage;
  ErrorHandler onerror;
  CloseHandler onclose;

  Result<void, Error> start();
  Result<void, Error> send(const Json &message);
  Result<void, Error> close();
  void deliver(const std::string &text);
  void ended();

 private:
  friend SocketTransport make(Socket socket, Parser parser);

  SocketTransport(Socket socket, Parser parser);

  enum class Phase { ready, open, closed };

  void finish();
  void receive(const std::string &text);

  Socket socket_;
  Parser parser_;
  std::deque<std::string> pending_;
  Phase phase_ = Phase::ready;
};

SocketTransport make(Socket socket, Parser parser = {});

}  // namespace lazycode::schema::mcp_socket_client
