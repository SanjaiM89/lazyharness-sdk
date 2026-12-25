#include "schema/session_hook_message.hpp"

#include <utility>

namespace lazycode::schema::session_hook_message {
namespace {

Json toProviderMetadata(const Json &value) {
  if (!value.is_object() || !value.contains("native")) return value;
  Json out = value;
  const Json native = out.at("native");
  out.erase("native");
  out["providerMetadata"] = native;
  return out;
}

Json toNative(const Json &value) {
  if (!value.is_object() || !value.contains("providerMetadata")) return value;
  Json out = value;
  const Json providerMetadata = out.at("providerMetadata");
  const bool hasNative = out.contains("native");
  out.erase("providerMetadata");
  if (!hasNative) out["native"] = providerMetadata;
  return out;
}

template <class Rename>
Json move(const Json &message, Rename rename) {
  if (!message.is_object()) return message;
  const Json renamed = rename(message);
  if (!message.contains("content") || !message["content"].is_array()) return renamed;
  Json content = Json::array();
  for (const Json &part : message.at("content")) content.push_back(rename(part));
  Json out = renamed;
  out["content"] = std::move(content);
  return out;
}

}  // namespace

Json toHook(const Json &message) { return move(message, toProviderMetadata); }

Json fromHook(const Json &message) { return move(message, toNative); }

}  // namespace lazycode::schema::session_hook_message
