#pragma once

#include <asio.hpp>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ai/claude_agent/error.hpp"
#include "schema/codec.hpp"

namespace lazycode::ai::claude_agent::claude::accounts {

inline constexpr const char *LAST = "last-account";

std::string key(const std::string &sessionID);

// The small key/value surface account rotation needs.
class Storage {
 public:
  virtual ~Storage() = default;

  virtual asio::awaitable<std::optional<lazycode::schema::Json>> get(const std::string &key) = 0;
  virtual asio::awaitable<void> set(const std::string &key, const std::string &value) = 0;
};

struct Request {
  // Only primary calls have one. Side calls run in a throwaway process.
  std::optional<std::string> sessionID;
  // Native OpenCode fork lineage, or the session supplying a side call.
  std::optional<std::string> sourceID;
  std::optional<std::map<std::string, std::string>> connection;
  std::function<void(const lazycode::schema::Json &)> emit;
};

class Sessions {
 public:
  virtual ~Sessions() = default;

  virtual asio::awaitable<void> run(const Request &request) = 0;
};

struct Options {
  error::Options errorOptions{};
  // Called with the from/to folders when a limited attempt is retried.
  std::function<void(const std::string &from, const std::string &to)> log;
};

// Holds non-visible SDK traffic until the first visible message, so a refused
// attempt can be discarded without showing its failure. Once a message has
// been shown, later traffic emits immediately and shown() stays true.
class Watch {
 public:
  explicit Watch(std::function<void(const lazycode::schema::Json &)> emit,
                 error::Options errorOptions = {});

  void emit(const lazycode::schema::Json &message);
  void flush();
  bool shown() const;
  std::optional<error::Failure> error() const;

 private:
  std::function<void(const lazycode::schema::Json &)> emit_;
  error::Driver driver_;
  std::optional<std::vector<lazycode::schema::Json>> held_;
  std::optional<error::Failure> failure_;
};

Watch watch(std::function<void(const lazycode::schema::Json &)> emit,
            error::Options errorOptions = {});

// Rotates only subscription logins across multiple config folders. API keys
// and tokens log in the same way in every folder and skip rotation.
class Accounts {
 public:
  Accounts(Sessions &sessions, Storage &storage, Options options = {});

  asio::awaitable<void> run(const Request &request, const std::vector<std::string> &configDirs);

 private:
  Sessions *sessions_;
  Storage *storage_;
  Options options_;
};

Accounts make(Sessions &sessions, Storage &storage, Options options = {});

}  // namespace lazycode::ai::claude_agent::claude::accounts
