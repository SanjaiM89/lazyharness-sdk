#include "ai/claude_agent/claude/accounts.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

namespace lazycode::ai::claude_agent::claude::accounts {
namespace {

using lazycode::schema::Json;

std::optional<std::string> stringField(const Json &object, const char *key) {
  if (!object.is_object()) return std::nullopt;
  const auto found = object.find(key);
  if (found == object.end() || !found->is_string()) return std::nullopt;
  return found->get<std::string>();
}

bool truthy(const Json *value) {
  if (value == nullptr) return false;
  if (value->is_null()) return false;
  if (value->is_boolean()) return value->get<bool>();
  if (value->is_string()) return !value->get<std::string>().empty();
  if (value->is_number()) return value->get<double>() != 0;
  return true;
}

const Json *field(const Json &object, const char *key) {
  if (!object.is_object()) return nullptr;
  const auto found = object.find(key);
  return found == object.end() ? nullptr : &*found;
}

bool nonEmpty(const std::optional<std::string> &value) {
  return value.has_value() && !value->empty();
}

}  // namespace

std::string key(const std::string &sessionID) { return "accounts/" + sessionID; }

Watch::Watch(std::function<void(const Json &)> emit, error::Options errorOptions)
    : emit_(std::move(emit)), driver_(std::move(errorOptions)), held_(std::vector<Json>{}) {}

Watch watch(std::function<void(const Json &)> emit, error::Options errorOptions) {
  return Watch(std::move(emit), std::move(errorOptions));
}

void Watch::emit(const Json &message) {
  if (auto failed = driver_(message)) failure_ = std::move(failed);
  if (!held_) {
    emit_(message);
    return;
  }
  const auto type = stringField(message, "type");
  const bool visible =
      type == std::optional<std::string>("stream_event") ||
      (type == std::optional<std::string>("assistant") && !truthy(field(message, "error")));
  if (!visible) {
    held_->push_back(message);
    return;
  }
  flush();
  emit_(message);
}

void Watch::flush() {
  if (!held_) return;
  auto messages = std::move(*held_);
  held_.reset();
  for (const auto &message : messages) emit_(message);
}

bool Watch::shown() const { return !held_.has_value(); }

std::optional<error::Failure> Watch::error() const { return failure_; }

Accounts::Accounts(Sessions &sessions, Storage &storage, Options options)
    : sessions_(&sessions), storage_(&storage), options_(std::move(options)) {}

Accounts make(Sessions &sessions, Storage &storage, Options options) {
  return Accounts(sessions, storage, std::move(options));
}

asio::awaitable<void> Accounts::run(const Request &request,
                                    const std::vector<std::string> &configDirs) {
  const auto &connection = request.connection;
  const auto connectionTruthy = [&](const char *name) {
    if (!connection) return false;
    const auto found = connection->find(name);
    return found != connection->end() && !found->second.empty();
  };
  // An API key or token logs in the same way whatever the folder, so those
  // requests never rotate.
  if (configDirs.size() < 2 || connectionTruthy("ANTHROPIC_API_KEY") ||
      connectionTruthy("ANTHROPIC_AUTH_TOKEN")) {
    co_await sessions_->run(request);
    co_return;
  }

  const auto read = [this](const std::string &storageKey)
      -> asio::awaitable<std::optional<std::string>> {
    auto value = co_await storage_->get(storageKey);
    if (!value || !value->is_string()) co_return std::nullopt;
    co_return value->get<std::string>();
  };

  std::optional<std::string> own;
  if (nonEmpty(request.sessionID)) own = co_await read(key(*request.sessionID));
  const auto last = co_await read(LAST);
  // Side calls and new forks start on their parent chat's account, which has
  // its transcript and prompt cache.
  std::optional<std::string> parent;
  if (!own && nonEmpty(request.sourceID)) parent = co_await read(key(*request.sourceID));
  const auto from = own ? own : (parent ? parent : last);

  std::size_t start = 0;
  if (from && !from->empty()) {
    const auto found = std::find(configDirs.begin(), configDirs.end(), *from);
    if (found != configDirs.end()) start = static_cast<std::size_t>(std::distance(configDirs.begin(), found));
  }
  std::vector<std::string> dirs;
  dirs.reserve(configDirs.size());
  dirs.insert(dirs.end(), configDirs.begin() + static_cast<std::ptrdiff_t>(start), configDirs.end());
  dirs.insert(dirs.end(), configDirs.begin(), configDirs.begin() + static_cast<std::ptrdiff_t>(start));

  for (std::size_t i = 0; i < dirs.size(); ++i) {
    const std::string &dir = dirs[i];
    Watch attempt = watch(request.emit, options_.errorOptions);
    Request attemptRequest = request;
    auto attemptConnection = connection.value_or(std::map<std::string, std::string>{});
    attemptConnection["CLAUDE_CONFIG_DIR"] = dir;
    attemptRequest.connection = std::move(attemptConnection);
    attemptRequest.emit = [&attempt](const Json &message) { attempt.emit(message); };
    co_await sessions_->run(attemptRequest);
    const auto failure = attempt.error();
    if (!failure) {
      // A side call never moves its chat, because the side call's model may
      // have hit a limit of its own.
      if (nonEmpty(request.sessionID) && (!own || *own != dir))
        co_await storage_->set(key(*request.sessionID), dir);
      if (!last || *last != dir) co_await storage_->set(LAST, dir);
      attempt.flush();
      co_return;
    }
    // Only a limit is worth another account. A retry after Claude has shown
    // output would repeat that output.
    if (!failure->limited || attempt.shown() || i + 1 == dirs.size()) {
      attempt.flush();
      co_return;
    }
    if (options_.log) options_.log(dir, dirs[i + 1]);
  }
}

}  // namespace lazycode::ai::claude_agent::claude::accounts
