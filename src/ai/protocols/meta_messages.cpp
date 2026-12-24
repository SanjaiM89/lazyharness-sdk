#include "ai/protocols/meta_messages.hpp"

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ai/protocols/anthropic_messages.hpp"
#include "ai/protocols/shared.hpp"
#include "ai/tool_updates.hpp"

namespace lazycode::ai::protocols::meta_messages {

namespace {

using Outcome = lazycode::Result<Json, schema::AIError>;

std::optional<std::string> stringField(const Json &object, const char *key) {
  const auto found = object.find(key);
  if (found == object.end() || found->is_null()) return std::nullopt;
  if (!found->is_string()) return std::nullopt;
  return found->get<std::string>();
}

Outcome lowerWebSearch(const Json &native) {
  if (!native.is_object()) return Outcome::err(shared::invalidRequest("Expected object at meta"));
  const auto type = stringField(native, "type");
  if (!type || *type != "web_search") {
    return Outcome::err(shared::invalidRequest(
        "Expected \"web_search\" at meta.type"));
  }
  if (const auto size = native.find("search_context_size"); size != native.end() && !size->is_null()) {
    if (!size->is_string())
      return Outcome::err(shared::invalidRequest("Expected string at meta.search_context_size"));
    return Outcome::err(shared::invalidRequest("Meta Messages does not support searchContextSize"));
  }
  Json out{{"type", "web_search"}, {"name", "web_search"}};
  if (const auto location = native.find("user_location"); location != native.end() && !location->is_null()) {
    if (!location->is_object())
      return Outcome::err(shared::invalidRequest("Expected object at meta.user_location"));
    const auto locationType = stringField(*location, "type");
    if (!locationType || *locationType != "approximate") {
      return Outcome::err(shared::invalidRequest(
          "Expected \"approximate\" at meta.user_location.type"));
    }
    Json lowered{{"type", "approximate"}};
    for (const char *key : {"city", "region", "country", "timezone"}) {
      const auto found = location->find(key);
      if (found == location->end() || found->is_null()) continue;
      if (!found->is_string())
        return Outcome::err(shared::invalidRequest(std::string("Expected string at meta.user_location.") + key));
      lowered[key] = *found;
    }
    out["user_location"] = std::move(lowered);
  }
  return Outcome::ok(std::move(out));
}

}  // namespace

asio::awaitable<Outcome> fromRequest(
    const route::Request &request,
    const std::function<asio::awaitable<Outcome>(const route::Request &)> &base) {
  auto built = co_await base(request);
  if (!built) co_return Outcome::err(built.error());
  Json body = std::move(built).value();
  if (!body.is_object()) co_return Outcome::ok(std::move(body));

  if (const auto messages = body.find("messages"); messages != body.end() && messages->is_array()) {
    Json rewritten = Json::array();
    for (const auto &message : *messages) {
      Json next = message;
      if (next.is_object() && next.value("role", std::string()) == "user") {
        Json videos = Json::array();
        Json content = Json::array();
        if (const auto existing = next.find("content"); existing != next.end() && existing->is_array()) {
          for (const auto &block : *existing) {
            if (block.is_object() && block.value("type", std::string()) == "tool_result") {
              const auto blockContent = block.find("content");
              if (blockContent != block.end() && blockContent->is_array()) {
                Json kept = Json::array();
                for (const auto &item : *blockContent) {
                  if (item.is_object() && item.value("type", std::string()) == "video")
                    videos.push_back(item);
                  else
                    kept.push_back(item);
                }
                Json replacement = block;
                replacement["content"] = std::move(kept);
                content.push_back(std::move(replacement));
                continue;
              }
            }
            content.push_back(block);
          }
        }
        if (!videos.empty()) {
          for (auto &video : videos) content.push_back(std::move(video));
          next["content"] = std::move(content);
        }
      }
      rewritten.push_back(std::move(next));
    }
    body["messages"] = std::move(rewritten);
  }

  if (const auto tools = body.find("tools"); tools != body.end() && tools->is_array()) {
    const auto definitions = lazycode::ai::flattenTools(request.tools);
    Json rewritten = Json::array();
    for (size_t index = 0; index < tools->size(); ++index) {
      Json tool = (*tools)[index];
      if (index < definitions.size() && definitions[index].native) {
        const auto native = definitions[index].native->find("meta");
        if (native != definitions[index].native->end() && !native->is_null()) {
          auto lowered = lowerWebSearch(*native);
          if (!lowered) co_return Outcome::err(lowered.error());
          tool = std::move(lowered).value();
        }
      }
      rewritten.push_back(std::move(tool));
    }
    body["tools"] = std::move(rewritten);
  }
  co_return Outcome::ok(std::move(body));
}

route::LanguageProtocol protocol() {
  route::protocol::ExtendPatch<Json, std::string, Json, Json, route::Request> patch;
  patch.id = "meta-messages";
  patch.from = [](const route::Request &request,
                  const std::function<asio::awaitable<Outcome>(const route::Request &)> &base) {
    return fromRequest(request, base);
  };
  return route::protocol::extend(anthropic_messages::protocol(), patch);
}

api::LanguageApi api() {
  return anthropic_messages::compatibleApi(
      protocol(), std::function<std::map<std::string, std::string>()>{[] { return std::map<std::string, std::string>{}; }});
}

}  // namespace lazycode::ai::protocols::meta_messages
