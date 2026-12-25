#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "schema/mcp_socket_client.hpp"

using lazycode::Result;
using namespace lazycode::schema;
using namespace lazycode::schema::mcp_socket_client;

namespace {

enum class Then { Nothing, Frame, End };

struct Op {
  enum class Kind { Frame, Start, Send, Close, End };
  Kind kind = Kind::Frame;
  bool valid = false;
  Then then = Then::Nothing;
};

template <class Frame, class End>
void react(Then then, Frame frame, End end) {
  switch (then) {
    case Then::Nothing:
      return;
    case Then::Frame:
      frame();
      return;
    case Then::End:
      end();
      return;
  }
}

}  // namespace

TEST_CASE("delivers, sends and closes as the model says for any sequence", "[mcp-socket-client]") {
  std::mt19937 rng(60694);
  const auto pick = [&rng](int bound) {
    return static_cast<int>(rng() % static_cast<unsigned>(bound));
  };

  for (int run = 0; run < 300; ++run) {
    std::vector<Op> ops;
    const int length = pick(21);
    ops.reserve(static_cast<std::size_t>(length));
    for (int index = 0; index < length; ++index) {
      Op op;
      if (pick(2) == 0) {
        op.kind = Op::Kind::Frame;
        op.valid = pick(2) == 0;
        switch (pick(3)) {
          case 0:
            op.then = Then::Nothing;
            break;
          case 1:
            op.then = Then::Frame;
            break;
          default:
            op.then = Then::End;
            break;
        }
      } else {
        switch (pick(4)) {
          case 0:
            op.kind = Op::Kind::Start;
            break;
          case 1:
            op.kind = Op::Kind::Send;
            break;
          case 2:
            op.kind = Op::Kind::Close;
            break;
          default:
            op.kind = Op::Kind::End;
            break;
        }
      }
      ops.push_back(op);
    }

    std::vector<std::string> socketSent;
    std::vector<std::optional<int>> socketClosed;
    Socket socket;
    socket.send = [&socketSent](const std::string &text) { socketSent.push_back(text); };
    socket.close = [&socketClosed](std::optional<int> code, std::optional<std::string>) {
      socketClosed.push_back(code);
    };
    auto transport = make(std::move(socket));

    std::vector<int> seenMessages;
    int seenErrors = 0;
    int seenCloses = 0;
    // What each frame asks the transport to do once it is delivered, by id.
    std::map<int, Then> after;
    int next = 0;
    std::function<void(bool, Then)> frame;
    frame = [&](bool valid, Then then) {
      const int id = next++;
      after[id] = then;
      if (valid) {
        const Json message{{"jsonrpc", "2.0"}, {"id", id}, {"method", "ping"}};
        transport.deliver(message.dump());
      } else {
        transport.deliver("not json");
      }
    };
    transport.onmessage = [&](const Json &message) {
      int id = -1;
      if (const auto found = message.find("id"); found != message.end()) {
        if (found->is_number_integer()) id = found->get<int>();
        else if (found->is_number_unsigned()) id = static_cast<int>(found->get<unsigned>());
      }
      seenMessages.push_back(id);
      Then then = Then::Nothing;
      if (const auto found = after.find(id); found != after.end()) then = found->second;
      react(then, [&] { frame(true, Then::Nothing); }, [&] { transport.ended(); });
    };
    transport.onerror = [&](const Error &) { ++seenErrors; };
    transport.onclose = [&] { ++seenCloses; };

    struct Item {
      int id;
      bool valid;
      Then then;
    };
    struct ModelState {
      // 0 = ready, 1 = open, 2 = closed
      int phase = 0;
      int next = 0;
      std::deque<Item> queue;
      bool flushing = false;
      std::vector<int> delivered;
      int errors = 0;
      int closes = 0;
      std::vector<std::optional<int>> closed;
      int sent = 0;
    };
    ModelState model;
    std::function<void()> end;
    std::function<void()> flush;
    std::function<void(bool, Then)> arrive;
    end = [&] {
      if (model.phase == 2) return;
      model.phase = 2;
      model.queue.clear();
      model.closes++;
    };
    flush = [&] {
      if (model.flushing) return;
      model.flushing = true;
      while (model.phase == 1 && !model.queue.empty()) {
        const Item item = model.queue.front();
        model.queue.pop_front();
        if (!item.valid) {
          model.errors++;
          continue;
        }
        model.delivered.push_back(item.id);
        react(item.then, [&] { arrive(true, Then::Nothing); }, end);
      }
      model.flushing = false;
    };
    arrive = [&](bool valid, Then then) {
      const Item item{model.next++, valid, then};
      if (model.phase == 2) return;
      model.queue.push_back(item);
      if (model.phase == 1) flush();
    };

    for (const Op &step : ops) {
      switch (step.kind) {
        case Op::Kind::Frame:
          arrive(step.valid, step.then);
          frame(step.valid, step.then);
          break;
        case Op::Kind::End:
          end();
          transport.ended();
          break;
        case Op::Kind::Send: {
          const Json message{{"jsonrpc", "2.0"}, {"id", "out"}, {"method", "ping"}};
          const bool sent = transport.send(message).hasValue();
          REQUIRE(sent == (model.phase == 1));
          if (sent) model.sent++;
          break;
        }
        case Op::Kind::Close:
          if (model.phase != 2) model.closed.push_back(1000);
          end();
          REQUIRE(transport.close().hasValue());
          break;
        case Op::Kind::Start: {
          const bool ready = model.phase == 0;
          if (ready) {
            model.phase = 1;
            flush();
          }
          const bool started = transport.start().hasValue();
          REQUIRE(started == ready);
          break;
        }
      }
    }

    REQUIRE(seenMessages == model.delivered);
    REQUIRE(seenErrors == model.errors);
    REQUIRE(seenCloses == model.closes);
    REQUIRE(socketClosed == model.closed);
    REQUIRE(socketSent.size() == static_cast<std::size_t>(model.sent));
  }
}

TEST_CASE("buffers frames before start and reports invalid frames without closing", "[mcp-socket-client]") {
  std::vector<std::string> sent;
  std::vector<std::optional<int>> closed;
  Socket socket;
  socket.send = [&sent](const std::string &text) { sent.push_back(text); };
  socket.close = [&closed](std::optional<int> code, std::optional<std::string>) {
    closed.push_back(code);
  };
  auto transport = make(std::move(socket));

  std::vector<int> messages;
  std::vector<Error> errors;
  int closes = 0;
  transport.onmessage = [&messages](const Json &message) {
    messages.push_back(message.at("id").get<int>());
  };
  transport.onerror = [&errors](const Error &error) { errors.push_back(error); };
  transport.onclose = [&closes] { ++closes; };

  transport.deliver(Json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "ping"}}.dump());
  transport.deliver("not json");
  transport.deliver(Json{{"jsonrpc", "2.0"}, {"id", 2}, {"method", "ping"}}.dump());
  CHECK(messages.empty());

  const Json outgoing{{"jsonrpc", "2.0"}, {"id", "out"}, {"method", "ping"}};
  const auto beforeStart = transport.send(outgoing);
  REQUIRE_FALSE(beforeStart.hasValue());
  CHECK(beforeStart.error().message == "Not connected");
  CHECK(transport.start().hasValue());
  REQUIRE(messages == std::vector<int>{1, 2});
  REQUIRE(errors.size() == 1);
  CHECK(errors[0].message == "Invalid MCP socket frame");
  REQUIRE(errors[0].cause.has_value());
  CHECK_FALSE(errors[0].cause->empty());
  CHECK(closes == 0);

  REQUIRE(transport.send(outgoing).hasValue());
  REQUIRE(sent.size() == 1);
  CHECK(Json::parse(sent[0], nullptr, false) == outgoing);
  const auto again = transport.start();
  REQUIRE_FALSE(again.hasValue());
  CHECK(again.error().message == "Socket transport already started");

  transport.deliver(Json{{"jsonrpc", "2.0"}, {"id", 3}, {"method", "ping"}}.dump());
  REQUIRE(messages == std::vector<int>{1, 2, 3});
  REQUIRE(transport.close().hasValue());
  REQUIRE(closed.size() == 1);
  REQUIRE(closed[0].has_value());
  CHECK(*closed[0] == 1000);
  CHECK(closes == 1);

  CHECK(transport.close().hasValue());
  CHECK(closed.size() == 1);
  CHECK(closes == 1);
  const auto afterClose = transport.send(outgoing);
  REQUIRE_FALSE(afterClose.hasValue());
  CHECK(afterClose.error().message == "Not connected");
  const auto restart = transport.start();
  REQUIRE_FALSE(restart.hasValue());
  CHECK(restart.error().message == "Not connected");
  transport.deliver(Json{{"jsonrpc", "2.0"}, {"id", 4}, {"method", "ping"}}.dump());
  transport.ended();
  CHECK(messages.size() == 3);
  CHECK(closes == 1);
}

TEST_CASE("validates default MCP JSON-RPC framing", "[mcp-socket-client]") {
  const auto valid = [](const char *text) { return parseJsonRpcMessage(text).hasValue(); };
  CHECK(valid(R"({"jsonrpc":"2.0","id":1,"method":"ping"})"));
  CHECK(valid(R"({"jsonrpc":"2.0","id":"a","method":"x","params":{}})"));
  CHECK(valid(R"({"jsonrpc":"2.0","id":1.0,"method":"ping"})"));
  CHECK(valid(R"({"jsonrpc":"2.0","method":"notifications/initialized"})"));
  CHECK(valid(R"({"jsonrpc":"2.0","id":1,"result":{}})"));
  CHECK(valid(R"({"jsonrpc":"2.0","id":1,"error":{"code":-32601,"message":"nope"}})"));
  CHECK(valid(R"({"jsonrpc":"2.0","id":1,"error":{"code":-32601,"message":"nope","data":{"x":1}}})"));

  CHECK_FALSE(valid("not json"));
  CHECK_FALSE(valid("[]"));
  CHECK_FALSE(valid(R"({"jsonrpc":"1.0","id":1,"method":"ping"})"));
  CHECK_FALSE(valid(R"({"id":1,"method":"ping"})"));
  CHECK_FALSE(valid(R"({"jsonrpc":"2.0","id":1})"));
  CHECK_FALSE(valid(R"({"jsonrpc":"2.0","id":1,"method":7})"));
  CHECK_FALSE(valid(R"({"jsonrpc":"2.0","id":null,"method":"ping"})"));
  CHECK_FALSE(valid(R"({"jsonrpc":"2.0","id":1.5,"method":"ping"})"));
  CHECK_FALSE(valid(R"({"jsonrpc":"2.0","id":true,"method":"ping"})"));
  CHECK_FALSE(valid(R"({"jsonrpc":"2.0","method":"ping","params":null})"));
  CHECK_FALSE(valid(R"({"jsonrpc":"2.0","method":"ping","params":[]})"));
  CHECK_FALSE(valid(R"({"jsonrpc":"2.0","id":1,"result":"ok"})"));
  CHECK_FALSE(valid(R"({"jsonrpc":"2.0","id":1,"error":{"code":1.5,"message":"x"}})"));
  CHECK_FALSE(valid(R"({"jsonrpc":"2.0","id":1,"error":{"code":-1}})"));
}

TEST_CASE("reports socket, parser and close failures while keeping close one-shot", "[mcp-socket-client]") {
  int closeCalls = 0;
  int closes = 0;
  std::vector<Error> errors;
  std::vector<int> messages;
  Socket socket;
  socket.send = [](const std::string &) { throw std::runtime_error("send failed"); };
  socket.close = [&closeCalls](std::optional<int>, std::optional<std::string>) {
    ++closeCalls;
    throw std::runtime_error("close failed");
  };
  Parser parser = [](const std::string &text) -> Result<Json, std::string> {
    if (text == "throw") throw std::runtime_error("parser boom");
    if (text == "bad") return Result<Json, std::string>::err("custom bad");
    return Result<Json, std::string>::ok(Json{{"value", std::stoi(text)}});
  };
  auto transport = make(std::move(socket), std::move(parser));
  transport.onmessage = [&messages](const Json &message) {
    messages.push_back(message.at("value").get<int>());
  };
  transport.onerror = [&errors](const Error &error) { errors.push_back(error); };
  transport.onclose = [&closes] { ++closes; };

  REQUIRE(transport.start().hasValue());
  transport.deliver("throw");
  transport.deliver("bad");
  transport.deliver("7");
  REQUIRE(errors.size() == 2);
  CHECK(errors[0].message == "Invalid MCP socket frame");
  REQUIRE(errors[0].cause.has_value());
  CHECK(*errors[0].cause == "parser boom");
  CHECK(errors[1].message == "Invalid MCP socket frame");
  REQUIRE(errors[1].cause.has_value());
  CHECK(*errors[1].cause == "custom bad");
  REQUIRE(messages == std::vector<int>{7});
  CHECK(closes == 0);

  const auto sent = transport.send(Json{{"x", 1}});
  REQUIRE_FALSE(sent.hasValue());
  CHECK(sent.error().message == "send failed");
  const auto closed = transport.close();
  REQUIRE_FALSE(closed.hasValue());
  CHECK(closed.error().message == "close failed");
  CHECK(closeCalls == 1);
  CHECK(closes == 1);
  transport.ended();
  CHECK(closes == 1);
  CHECK(transport.close().hasValue());
  CHECK(closeCalls == 1);
  CHECK(closes == 1);
}
