#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace lazycode::server {

inline constexpr int64_t SESSION_COOKIE_SECONDS = 400 * 24 * 60 * 60;
inline constexpr int64_t FILE_TICKET_TTL_SECONDS = 60 * 60;

struct DecodedCredentials {
  std::string username;
  std::string password;
};

struct AuthInfo {
  std::optional<std::string> password;
  std::string username = "opencode";
};

struct FileTicket {
  std::string ticket;
  int64_t expires = 0;
};

int64_t currentTimeMillis();

bool required(const AuthInfo &config);
bool authorized(const DecodedCredentials &credentials, const AuthInfo &config);
std::optional<std::string> issueSession(const AuthInfo &config,
                                        int64_t now = currentTimeMillis());
bool verifySession(const std::string &token, const AuthInfo &config);
std::optional<FileTicket> issueFileTicket(const AuthInfo &config,
                                          const std::string &path,
                                          int64_t now = currentTimeMillis());
bool verifyFileTicket(const std::string &ticket, const std::string &path,
                      const AuthInfo &config,
                      int64_t now = currentTimeMillis());

}  // namespace lazycode::server
