#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <string>
#include <thread>

#include "util/pty_ticket.hpp"

using namespace lazycode::util::pty_ticket;

TEST_CASE("consumes tickets once", "[pty-ticket]") {
  Store tickets;
  const Scope scope{"pty_1", std::nullopt, "/tmp/a", std::nullopt};
  const auto issued = tickets.issue(scope);

  REQUIRE(tickets.consume({issued.ticket, scope.ptyID, scope.mcpClient, scope.directory, scope.workspaceID}));
  REQUIRE_FALSE(tickets.consume({issued.ticket, scope.ptyID, scope.mcpClient, scope.directory, scope.workspaceID}));
  REQUIRE(issued.expires_in == 60);
}

TEST_CASE("rejects tickets scoped to a different request", "[pty-ticket]") {
  Store tickets;
  const auto issued = tickets.issue(Scope{"pty_1", std::nullopt, "/tmp/a", std::nullopt});

  REQUIRE_FALSE(tickets.consume({issued.ticket, "pty_1", std::nullopt, "/tmp/b", std::nullopt}));
  REQUIRE(tickets.consume({issued.ticket, "pty_1", std::nullopt, "/tmp/a", std::nullopt}));
}

TEST_CASE("rejects tickets after the TTL elapses", "[pty-ticket]") {
  Store tickets(std::chrono::milliseconds(5));
  const auto issued = tickets.issue(Scope{"pty_1", std::nullopt, std::nullopt, std::nullopt});
  REQUIRE(issued.expires_in == 1);

  std::this_thread::sleep_for(std::chrono::milliseconds(25));

  REQUIRE_FALSE(tickets.consume({issued.ticket, "pty_1", std::nullopt, std::nullopt, std::nullopt}));
}

TEST_CASE("rejects tickets scoped to a different workspace", "[pty-ticket]") {
  Store tickets;
  const auto issued = tickets.issue(Scope{"pty_1", std::nullopt, std::nullopt, "wrk_1"});

  REQUIRE_FALSE(tickets.consume({issued.ticket, "pty_1", std::nullopt, std::nullopt, "wrk_2"}));
  REQUIRE(tickets.consume({issued.ticket, "pty_1", std::nullopt, std::nullopt, "wrk_1"}));
}

TEST_CASE("keeps PTY and client MCP targets apart", "[pty-ticket]") {
  Store tickets;
  const auto pty = tickets.issue(Scope{"pty_1", std::nullopt, "/tmp/a", std::nullopt});
  const auto mcp = tickets.issue(Scope{std::nullopt, "tui", "/tmp/a", std::nullopt});

  REQUIRE_FALSE(tickets.consume({pty.ticket, std::nullopt, "tui", "/tmp/a", std::nullopt}));
  REQUIRE_FALSE(tickets.consume({mcp.ticket, std::nullopt, "web", "/tmp/a", std::nullopt}));
  REQUIRE(tickets.consume({mcp.ticket, std::nullopt, "tui", "/tmp/a", std::nullopt}));
}
