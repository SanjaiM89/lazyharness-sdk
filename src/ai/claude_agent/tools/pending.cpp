#include "ai/claude_agent/tools/pending.hpp"

#include <map>
#include <stdexcept>
#include <utility>

namespace lazycode::ai::claude_agent::tools::pending {

struct Pending::Impl {
  struct Call {
    std::string name;
    std::optional<result::Result> result;
    std::shared_ptr<asio::steady_timer> timer;
  };

  std::map<std::string, std::shared_ptr<Call>> calls;
  std::map<std::string, std::optional<std::vector<schema::Json>>> replacements;
  std::optional<std::string> next;

  std::shared_ptr<Call> expect(const std::string &id, const std::string &name) {
    const auto found = calls.find(id);
    if (found != calls.end()) {
      if (found->second->name != name) throw std::runtime_error("Mismatched Claude tool call " + id);
      return found->second;
    }
    auto call = std::make_shared<Call>();
    call->name = name;
    calls.emplace(id, call);
    return call;
  }
};

Pending::Pending() : impl_(std::make_shared<Impl>()) {}

void Pending::expect(const std::string &id, const std::string &name) { impl_->expect(id, name); }

void Pending::before(const std::string &id, const std::string &name) {
  impl_->expect(id, name);
  impl_->next = id;
}

asio::awaitable<schema::Json> Pending::call(std::string name) {
  const auto executor = co_await asio::this_coro::executor;
  auto impl = impl_;
  const std::optional<std::string> id = std::exchange(impl->next, std::nullopt);
  if (!id) throw std::runtime_error("Claude invoked an OpenCode tool without its PreToolUse ID");
  auto call = impl->expect(*id, name);

  while (!call->result.has_value()) {
    if (!call->timer) {
      call->timer = std::make_shared<asio::steady_timer>(executor);
      call->timer->expires_at(asio::steady_timer::time_point::max());
    }
    asio::error_code ignored;
    co_await call->timer->async_wait(asio::redirect_error(asio::use_awaitable, ignored));
  }

  result::Result resolved = std::move(*call->result);
  if (resolved.replacement) impl->replacements[*id] = resolved.replacement;
  const auto found = impl->calls.find(*id);
  if (found != impl->calls.end() && found->second == call) impl->calls.erase(found);
  co_return resolved.mcp;
}

void Pending::resolve(const std::string &id, result::Result value) {
  const auto found = impl_->calls.find(id);
  if (found == impl_->calls.end()) throw std::runtime_error("No waiting Claude tool call " + id);
  const auto &call = found->second;
  if (call->result.has_value()) return;
  call->result = std::move(value);
  if (call->timer) call->timer->cancel();
}

std::optional<std::vector<schema::Json>> Pending::after(const std::string &id) {
  const auto found = impl_->replacements.find(id);
  if (found == impl_->replacements.end()) return std::nullopt;
  std::optional<std::vector<schema::Json>> replacement = std::move(found->second);
  impl_->replacements.erase(found);
  return replacement;
}

void Pending::clear() {
  result::Result cancelled;
  cancelled.mcp = schema::Json{{"isError", true},
                               {"content", schema::Json::array({schema::Json{{"type", "text"},
                                                                            {"text", "Cancelled by user."}}})}};
  for (auto &[id, call] : impl_->calls) {
    (void)id;
    if (!call->result) call->result = cancelled;
    if (call->timer) call->timer->cancel();
  }
  impl_->calls.clear();
  impl_->replacements.clear();
  impl_->next.reset();
}

Pending make() { return Pending(); }

}  // namespace lazycode::ai::claude_agent::tools::pending
