#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <optional>
#include <string>

#include "server/auth.hpp"

namespace {
using namespace lazycode::server;

AuthInfo config(std::optional<std::string> password) {
  AuthInfo info;
  info.password = std::move(password);
  info.username = "opencode";
  return info;
}
}  // namespace

TEST_CASE("accepts only the fixed opencode username", "[server][auth]") {
  const AuthInfo info = config("secret");
  REQUIRE(authorized({"opencode", "secret"}, info));
  REQUIRE_FALSE(authorized({"custom", "secret"}, info));
}

TEST_CASE("session tokens do not expire, resist tampering, and are revoked by changing the password", "[server][auth]") {
  const AuthInfo info = config("secret");
  const int64_t now = currentTimeMillis();
  const auto token = issueSession(info, now);
  REQUIRE(token.has_value());
  REQUIRE(verifySession(*token, info));
  REQUIRE(authorized({"opencode", *token}, info));
  const auto past = issueSession(info, now - (SESSION_COOKIE_SECONDS + 60) * 1000);
  REQUIRE(past.has_value());
  REQUIRE(std::stoll(past->substr(0, past->find('.'))) * 1000 < now);
  REQUIRE(verifySession(*past, info));
  REQUIRE(authorized({"opencode", *past}, info));
  REQUIRE_FALSE(verifySession(*past, config("rotated")));
  REQUIRE_FALSE(verifySession(*token + "x", info));
  const auto dot = token->find('.');
  const int64_t stamp = std::stoll(token->substr(0, dot));
  REQUIRE(stamp == now / 1000 + SESSION_COOKIE_SECONDS);
  REQUIRE_FALSE(verifySession(std::to_string(stamp + 1) + token->substr(dot), info));
  REQUIRE_FALSE(verifySession(*token, config("rotated")));
  REQUIRE_FALSE(issueSession(config(std::nullopt), now).has_value());
}

TEST_CASE("file tickets are scoped to one path, expire, resist tampering, and never pass as sessions", "[server][auth]") {
  const AuthInfo info = config("secret");
  const int64_t now = currentTimeMillis();
  const std::string path = "gpu:~/clip.mp4";
  const auto issued = issueFileTicket(info, path, now);
  REQUIRE(issued.has_value());
  const std::string ticket = issued->ticket;
  REQUIRE(issued->expires == (now / 1000 + FILE_TICKET_TTL_SECONDS) * 1000);
  REQUIRE(verifyFileTicket(ticket, path, info, now));
  REQUIRE_FALSE(verifyFileTicket(ticket, "gpu:~/other.mp4", info, now));
  REQUIRE_FALSE(verifyFileTicket(ticket, path, info, issued->expires));
  REQUIRE_FALSE(verifyFileTicket(ticket + "x", path, info, now));
  const auto dot = ticket.find('.');
  const int64_t stamp = std::stoll(ticket.substr(0, dot));
  REQUIRE_FALSE(verifyFileTicket(std::to_string(stamp + 1) + ticket.substr(dot), path, info, now));
  REQUIRE_FALSE(verifyFileTicket(ticket, path, config("rotated"), now));
  REQUIRE_FALSE(verifySession(ticket, info));
  REQUIRE_FALSE(authorized({"opencode", ticket}, info));
  const auto session = issueSession(info, now);
  REQUIRE(session.has_value());
  REQUIRE_FALSE(verifyFileTicket(*session, path, info, now));
  REQUIRE_FALSE(issueFileTicket(config(std::nullopt), path, now).has_value());
}

TEST_CASE("empty passwords disable auth consistently and non-canonical expiry strings are rejected", "[server][auth]") {
  const AuthInfo empty = config("");
  REQUIRE_FALSE(required(empty));
  REQUIRE_FALSE(authorized({"opencode", ""}, empty));
  REQUIRE_FALSE(issueSession(empty).has_value());
  REQUIRE_FALSE(verifySession("1.abc", empty));
  REQUIRE_FALSE(issueFileTicket(empty, "gpu:~/a.png").has_value());
  REQUIRE_FALSE(verifyFileTicket("1.abc", "gpu:~/a.png", empty));

  const AuthInfo info = config("secret");
  const int64_t now = currentTimeMillis();
  const auto session = issueSession(info, now);
  const auto file = issueFileTicket(info, "gpu:~/a.png", now);
  REQUIRE(session.has_value());
  REQUIRE(file.has_value());
  const auto sessionDot = session->find('.');
  const std::string sessionExp = session->substr(0, sessionDot);
  const std::string sessionMac = session->substr(sessionDot + 1);
  const auto fileDot = file->ticket.find('.');
  const std::string fileExp = file->ticket.substr(0, fileDot);
  const std::string fileMac = file->ticket.substr(fileDot + 1);
  REQUIRE_FALSE(verifySession(" " + sessionExp + "." + sessionMac, info));
  REQUIRE_FALSE(verifySession("+" + sessionExp + "." + sessionMac, info));
  char hex[32];
  std::snprintf(hex, sizeof(hex), "0x%llx", static_cast<unsigned long long>(std::stoll(sessionExp)));
  REQUIRE_FALSE(verifySession(std::string(hex) + "." + sessionMac, info));
  REQUIRE_FALSE(verifyFileTicket(" " + fileExp + "." + fileMac, "gpu:~/a.png", info, now));
  REQUIRE_FALSE(verifyFileTicket("+" + fileExp + "." + fileMac, "gpu:~/a.png", info, now));
}
