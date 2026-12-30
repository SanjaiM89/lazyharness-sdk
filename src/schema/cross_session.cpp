#include "schema/cross_session.hpp"

#include <utility>

namespace lazycode::schema::cross_session {
namespace {

bool nonEmptyString(const Json &value) { return value.is_string() && !value.get_ref<const std::string &>().empty(); }

}  // namespace

std::optional<Origin> decodeOrigin(const Json &metadata) {
  if (!metadata.is_object()) return std::nullopt;
  const auto origin = metadata.find(std::string(originKey));
  if (origin == metadata.end() || !origin->is_object()) return std::nullopt;
  const auto session = origin->find("sessionID");
  if (session == origin->end() || !session->is_string()) return std::nullopt;
  auto sessionID = session_id::decode(session->get_ref<const std::string &>());
  if (!sessionID) return std::nullopt;
  return Origin{std::move(*sessionID)};
}

Json metadata(const session_id::SessionID &sessionID) {
  return Json{{std::string(originKey), Json{{"sessionID", sessionID}}}};
}

std::string noticeText(const session_id::SessionID &sessionID) {
  return "[From session " + sessionID +
         " — respond normally here, do not reply back unless asked]";
}

std::vector<Json> notice(const std::vector<Json> &messages) {
  std::vector<Json> out;
  out.reserve(messages.size());
  for (const Json &message : messages) {
    if (!message.is_object()) {
      out.push_back(message);
      continue;
    }
    const auto role = message.find("role");
    const auto fields = message.find("metadata");
    if (role == message.end() || !role->is_string() || role->get_ref<const std::string &>() != "user" ||
        fields == message.end()) {
      out.push_back(message);
      continue;
    }
    const auto origin = decodeOrigin(*fields);
    if (!origin) {
      out.push_back(message);
      continue;
    }
    Json reminder = Json::object();
    reminder["role"] = "user";
    reminder["content"] = Json::array({Json{{"type", "text"}, {"text", noticeText(origin->sessionID)}}});
    out.push_back(std::move(reminder));
    out.push_back(message);
  }
  return out;
}

std::optional<CreateInput> decodeCreateInput(const Json &input) {
  if (!input.is_object()) return std::nullopt;
  CreateInput out;
  for (const auto &[key, target] : std::initializer_list<std::pair<std::string_view, std::optional<std::string> *>>{
           {"title", &out.title},
           {"directory", &out.directory},
           {"agent", &out.agent},
           {"model", &out.model},
           {"prompt", &out.prompt}}) {
    const auto it = input.find(std::string(key));
    if (it == input.end()) continue;
    if (!nonEmptyString(*it)) return std::nullopt;
    *target = it->get<std::string>();
  }
  return out;
}

std::optional<PromptInput> decodePromptInput(const Json &input) {
  if (!input.is_object()) return std::nullopt;
  const auto session = input.find("sessionID");
  if (session == input.end() || !session->is_string()) return std::nullopt;
  auto sessionID = session_id::decode(session->get_ref<const std::string &>());
  if (!sessionID) return std::nullopt;
  const auto text = input.find("text");
  if (text == input.end() || !nonEmptyString(*text)) return std::nullopt;
  PromptInput out;
  out.sessionID = std::move(*sessionID);
  out.text = text->get<std::string>();
  const auto queue = input.find("queue");
  if (queue != input.end()) {
    if (!queue->is_boolean()) return std::nullopt;
    out.queue = queue->get<bool>();
  }
  return out;
}

}  // namespace lazycode::schema::cross_session
