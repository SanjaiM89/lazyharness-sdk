#include "schema/session_synthetic.hpp"

#include <utility>

namespace lazycode::schema::session_synthetic {

namespace {

Result<session_inbox::Info, Error> conflict(const SessionID &sessionID, const MessageID &inputID) {
  return Result<session_inbox::Info, Error>::err(session_errors::SyntheticConflictError{sessionID, inputID});
}

}  // namespace

Result<session_inbox::Info, Error> make(const Input &input, const Services &services) {
  const auto get = [&]() -> std::optional<session::Info> {
    return services.get ? services.get(input.sessionID) : std::nullopt;
  };
  if (!get()) {
    return Result<session_inbox::Info, Error>::err(session_errors::NotFoundError{input.sessionID});
  }

  const MessageID id = input.id ? *input.id : session_message::createID();
  session_inbox::ItemSynthetic item;
  item.payload = session_inbox::SyntheticPayload{input.text, input.description, input.metadata};
  item.delivery = input.delivery.value_or(session_inbox::Delivery::steer);

  const bool resume = input.resume.value_or(true);
  AdmitRequest request;
  request.id = id;
  request.sessionID = input.sessionID;
  request.item = std::move(item);
  if (resume) request.wake = true;

  if (!services.admit) return conflict(input.sessionID, id);
  Result<session_inbox::Info, AdmitError> admitted = services.admit(request);
  if (!admitted.hasValue()) {
    if (std::holds_alternative<LifecycleConflict>(admitted.error())) {
      return conflict(input.sessionID, id);
    }
    return Result<session_inbox::Info, Error>::err(std::get<session_errors::NotFoundError>(admitted.error()));
  }

  const auto *synthetic = std::get_if<session_inbox::Synthetic>(&admitted.value());
  if (synthetic == nullptr || synthetic->enqueued.sessionID != input.sessionID) {
    return conflict(input.sessionID, id);
  }

  if (resume) {
    const auto current = get();
    if (!current) {
      return Result<session_inbox::Info, Error>::err(session_errors::NotFoundError{input.sessionID});
    }
    if (!current->revert && services.poke) services.poke(input.sessionID);
  }
  return Result<session_inbox::Info, Error>::ok(std::move(admitted.value()));
}

}  // namespace lazycode::schema::session_synthetic
