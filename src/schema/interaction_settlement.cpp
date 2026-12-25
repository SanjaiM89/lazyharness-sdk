#include "schema/interaction_settlement.hpp"

namespace lazycode::schema::interaction_settlement {

Result<void, std::string> settle(const Input &input) {
  if (input.forms) {
    if (!input.forms->list || !input.forms->cancel) {
      return Result<void, std::string>::err("forms callbacks are required");
    }
    auto pending = input.forms->list(input.sessionID);
    if (!pending) return Result<void, std::string>::err(pending.error());
    for (const auto &pendingForm : pending.value()) {
      const auto ignored = input.forms->cancel(pendingForm.id);
      (void)ignored;
    }
  }

  if (input.permission) {
    if (!input.permission->forSession || !input.permission->reply) {
      return Result<void, std::string>::err("permission callbacks are required");
    }
    auto pending = input.permission->forSession(input.sessionID);
    if (!pending) return Result<void, std::string>::err(pending.error());
    for (const auto &request : pending.value()) {
      const auto ignored = input.permission->reply(
          Permission::ReplyInput{request.id, permission::Reply::reject, std::nullopt});
      (void)ignored;
    }
  }

  return Result<void, std::string>::ok();
}

}  // namespace lazycode::schema::interaction_settlement
