#include "ai/provider_package_metadata.hpp"

#include <map>

namespace lazycode::ai::provider_package_metadata {
namespace {

constexpr std::string_view aisdkPrefix = "aisdk:";
constexpr std::string_view legacyScope = "@opencode-ai/ai/";

using PackageMap = std::map<std::string, PackageInfo>;

const PackageMap &packages() {
  static const PackageMap value = {
      {"@opencode/ai/providers/alibaba", PackageInfo{"alibaba", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/alibaba/chat", PackageInfo{"alibaba", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/alibaba/embeddings", PackageInfo{"alibaba", "openai-embeddings", "api-key"}},
      {"@opencode/ai/providers/alibaba/images", PackageInfo{"alibaba", "alibaba-images", "api-key"}},
      {"@opencode/ai/providers/alibaba/messages", PackageInfo{"alibaba", "messages", "api-key"}},
      {"@opencode/ai/providers/alibaba/responses", PackageInfo{"alibaba", "responses", "api-key"}},
      {"@opencode/ai/providers/amazon-bedrock", PackageInfo{"amazon-bedrock", "converse", "sigv4"}},
      {"@opencode/ai/providers/amazon-bedrock/mantle", PackageInfo{"amazon-bedrock", "responses", "sigv4"}},
      {"@opencode/ai/providers/amazon-bedrock/mantle/chat", PackageInfo{"amazon-bedrock", "chat-completions", "sigv4"}},
      {"@opencode/ai/providers/amazon-bedrock/mantle/messages", PackageInfo{"amazon-bedrock", "messages", "sigv4"}},
      {"@opencode/ai/providers/amazon-bedrock/mantle/responses", PackageInfo{"amazon-bedrock", "responses", "sigv4"}},
      {"@opencode/ai/providers/anthropic", PackageInfo{"anthropic", "messages", "auth-token"}},
      {"@opencode/ai/providers/anthropic-compatible", PackageInfo{"anthropic-compatible", "messages", "auth-token"}},
      {"@opencode/ai/providers/azure", PackageInfo{"azure", "responses", "api-key"}},
      {"@opencode/ai/providers/azure/chat", PackageInfo{"azure", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/azure/decisions", PackageInfo{"azure", "openai-decisions", "api-key"}},
      {"@opencode/ai/providers/azure/embeddings", PackageInfo{"azure", "openai-embeddings", "api-key"}},
      {"@opencode/ai/providers/azure/images", PackageInfo{"azure", "openai-images", "api-key"}},
      {"@opencode/ai/providers/azure/messages", PackageInfo{"azure", "messages", "api-key"}},
      {"@opencode/ai/providers/azure/responses", PackageInfo{"azure", "responses", "api-key"}},
      {"@opencode/ai/providers/baseten", PackageInfo{"baseten", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/baseten/decisions", PackageInfo{"baseten", "baseten-system-one", "api-key"}},
      {"@opencode/ai/providers/byteplus/videos", PackageInfo{"byteplus", "seedance-video", "api-key"}},
      {"@opencode/ai/providers/cerebras", PackageInfo{"cerebras", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/cloudflare-ai-gateway", PackageInfo{"cloudflare-ai-gateway", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/cloudflare-ai-gateway/decisions", PackageInfo{"cloudflare-ai-gateway", "cloudflare-run-decisions", "api-key"}},
      {"@opencode/ai/providers/cloudflare-workers-ai", PackageInfo{"cloudflare-workers-ai", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/cloudflare-workers-ai/decisions", PackageInfo{"cloudflare-workers-ai", "cloudflare-run-decisions", "api-key"}},
      {"@opencode/ai/providers/cloudflare-workers-ai/images", PackageInfo{"cloudflare-workers-ai", "cloudflare-workers-ai-images", "api-key"}},
      {"@opencode/ai/providers/cohere", PackageInfo{"cohere", "cohere-chat", "api-key"}},
      {"@opencode/ai/providers/cohere/chat", PackageInfo{"cohere", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/cohere/embeddings", PackageInfo{"cohere", "openai-embeddings", "api-key"}},
      {"@opencode/ai/providers/deepgram/transcriptions", PackageInfo{"deepgram", "deepgram-transcription", "api-key"}},
      {"@opencode/ai/providers/deepinfra", PackageInfo{"deepinfra", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/deepinfra/embeddings", PackageInfo{"deepinfra", "openai-embeddings", "api-key"}},
      {"@opencode/ai/providers/deepinfra/images", PackageInfo{"deepinfra", "openai-images", "api-key"}},
      {"@opencode/ai/providers/deepseek", PackageInfo{"deepseek", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/digitalocean", PackageInfo{"digitalocean", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/digitalocean/decisions", PackageInfo{"digitalocean", "system-one", "api-key"}},
      {"@opencode/ai/providers/digitalocean/embeddings", PackageInfo{"digitalocean", "openai-embeddings", "api-key"}},
      {"@opencode/ai/providers/digitalocean/images", PackageInfo{"digitalocean", "openai-images", "api-key"}},
      {"@opencode/ai/providers/digitalocean/responses", PackageInfo{"digitalocean", "responses", "api-key"}},
      {"@opencode/ai/providers/fireworks", PackageInfo{"fireworks", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/fireworks/embeddings", PackageInfo{"fireworks", "openai-embeddings", "api-key"}},
      {"@opencode/ai/providers/google", PackageInfo{"google", "generate-content", "api-key"}},
      {"@opencode/ai/providers/google-vertex", PackageInfo{"google-vertex", "generate-content", "access-token"}},
      {"@opencode/ai/providers/google-vertex-messages", PackageInfo{"google-vertex", "messages", "access-token"}},
      {"@opencode/ai/providers/google-vertex/chat", PackageInfo{"google-vertex", "chat-completions", "access-token"}},
      {"@opencode/ai/providers/google-vertex/decisions", PackageInfo{"google-vertex", "google-decisions", "access-token"}},
      {"@opencode/ai/providers/google-vertex/embeddings", PackageInfo{"google-vertex", "google-vertex-predict-embeddings", "access-token"}},
      {"@opencode/ai/providers/google-vertex/gemini", PackageInfo{"google-vertex", "generate-content", "access-token"}},
      {"@opencode/ai/providers/google-vertex/images", PackageInfo{"google-vertex", "google-images", "access-token"}},
      {"@opencode/ai/providers/google-vertex/interactions", PackageInfo{"google-vertex", "interactions", "access-token"}},
      {"@opencode/ai/providers/google-vertex/interactions-images", PackageInfo{"google-vertex", "interactions-images", "access-token"}},
      {"@opencode/ai/providers/google-vertex/messages", PackageInfo{"google-vertex", "messages", "access-token"}},
      {"@opencode/ai/providers/google-vertex/mistral", PackageInfo{"google-vertex", "mistral-chat", "access-token"}},
      {"@opencode/ai/providers/google-vertex/responses", PackageInfo{"google-vertex", "responses", "access-token"}},
      {"@opencode/ai/providers/google-vertex/speech", PackageInfo{"google-vertex", "google-speech", "access-token"}},
      {"@opencode/ai/providers/google-vertex/transcriptions", PackageInfo{"google-vertex", "google-transcription", "access-token"}},
      {"@opencode/ai/providers/google/decisions", PackageInfo{"google", "google-decisions", "api-key"}},
      {"@opencode/ai/providers/google/embeddings", PackageInfo{"google", "google-embed-content", "api-key"}},
      {"@opencode/ai/providers/google/images", PackageInfo{"google", "google-images", "api-key"}},
      {"@opencode/ai/providers/google/interactions", PackageInfo{"google", "interactions", "api-key"}},
      {"@opencode/ai/providers/google/interactions-images", PackageInfo{"google", "interactions-images", "api-key"}},
      {"@opencode/ai/providers/google/speech", PackageInfo{"google", "google-speech", "api-key"}},
      {"@opencode/ai/providers/google/transcriptions", PackageInfo{"google", "google-transcription", "api-key"}},
      {"@opencode/ai/providers/google/videos", PackageInfo{"google", "google-interactions-video", "api-key"}},
      {"@opencode/ai/providers/groq", PackageInfo{"groq", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/meta", PackageInfo{"meta", "responses", "api-key"}},
      {"@opencode/ai/providers/meta/chat", PackageInfo{"meta", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/meta/images", PackageInfo{"meta", "meta-images", "api-key"}},
      {"@opencode/ai/providers/meta/messages", PackageInfo{"meta", "messages", "api-key"}},
      {"@opencode/ai/providers/meta/responses", PackageInfo{"meta", "responses", "api-key"}},
      {"@opencode/ai/providers/meta/videos", PackageInfo{"meta", "meta-video", "api-key"}},
      {"@opencode/ai/providers/minimax", PackageInfo{"minimax", "messages", "api-key"}},
      {"@opencode/ai/providers/minimax/chat", PackageInfo{"minimax", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/minimax/images", PackageInfo{"minimax", "minimax-images", "api-key"}},
      {"@opencode/ai/providers/minimax/messages", PackageInfo{"minimax", "messages", "api-key"}},
      {"@opencode/ai/providers/minimax/responses", PackageInfo{"minimax", "responses", "api-key"}},
      {"@opencode/ai/providers/minimax/videos", PackageInfo{"minimax", "minimax-video", "api-key"}},
      {"@opencode/ai/providers/mistral", PackageInfo{"mistral", "mistral-chat", "api-key"}},
      {"@opencode/ai/providers/moonshot", PackageInfo{"moonshotai", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/moonshot/chat", PackageInfo{"moonshotai", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/moonshot/messages", PackageInfo{"moonshotai", "messages", "api-key"}},
      {"@opencode/ai/providers/moonshot/responses", PackageInfo{"moonshotai", "responses", "api-key"}},
      {"@opencode/ai/providers/openai", PackageInfo{"openai", "responses", "api-key"}},
      {"@opencode/ai/providers/openai-compatible", PackageInfo{"openai-compatible", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/openai-compatible/decisions", PackageInfo{"openai-compatible", "system-one", "api-key"}},
      {"@opencode/ai/providers/openai-compatible/embeddings", PackageInfo{"openai-compatible", "openai-embeddings", "api-key"}},
      {"@opencode/ai/providers/openai-compatible/images", PackageInfo{"openai-compatible", "openai-images", "api-key"}},
      {"@opencode/ai/providers/openai-compatible/responses", PackageInfo{"openai-compatible", "responses", "api-key"}},
      {"@opencode/ai/providers/openai-compatible/speech", PackageInfo{"openai-compatible", "openai-speech", "api-key"}},
      {"@opencode/ai/providers/openai-compatible/transcriptions", PackageInfo{"openai-compatible", "openai-transcription", "api-key"}},
      {"@opencode/ai/providers/openai/chat", PackageInfo{"openai", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/openai/decisions", PackageInfo{"openai", "openai-decisions", "api-key"}},
      {"@opencode/ai/providers/openai/embeddings", PackageInfo{"openai", "openai-embeddings", "api-key"}},
      {"@opencode/ai/providers/openai/images", PackageInfo{"openai", "openai-images", "api-key"}},
      {"@opencode/ai/providers/openai/responses", PackageInfo{"openai", "responses", "api-key"}},
      {"@opencode/ai/providers/openai/speech", PackageInfo{"openai", "openai-speech", "api-key"}},
      {"@opencode/ai/providers/openai/transcriptions", PackageInfo{"openai", "openai-transcription", "api-key"}},
      {"@opencode/ai/providers/opencode", PackageInfo{"opencode", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/opencode/decisions", PackageInfo{"opencode", "system-one", "api-key"}},
      {"@opencode/ai/providers/opencode/speech", PackageInfo{"opencode", "openai-speech", "api-key"}},
      {"@opencode/ai/providers/opencode/transcriptions", PackageInfo{"opencode", "openai-transcription", "api-key"}},
      {"@opencode/ai/providers/openrouter", PackageInfo{"openrouter", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/openrouter/decisions", PackageInfo{"openrouter", "system-one", "api-key"}},
      {"@opencode/ai/providers/openrouter/embeddings", PackageInfo{"openrouter", "openai-embeddings", "api-key"}},
      {"@opencode/ai/providers/openrouter/images", PackageInfo{"openrouter", "openai-images", "api-key"}},
      {"@opencode/ai/providers/openrouter/responses", PackageInfo{"openrouter", "responses", "api-key"}},
      {"@opencode/ai/providers/openrouter/videos", PackageInfo{"openrouter", "openrouter-video", "api-key"}},
      {"@opencode/ai/providers/togetherai", PackageInfo{"togetherai", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/typesafe-ai/decisions", PackageInfo{"typesafe-ai", "system-one", "api-key"}},
      {"@opencode/ai/providers/venice", PackageInfo{"venice", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/venice/responses", PackageInfo{"venice", "responses", "api-key"}},
      {"@opencode/ai/providers/vercel-ai-gateway", PackageInfo{"vercel-ai-gateway", "messages", "api-key"}},
      {"@opencode/ai/providers/vercel-ai-gateway/chat", PackageInfo{"vercel-ai-gateway", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/vercel-ai-gateway/decisions", PackageInfo{"vercel-ai-gateway", "openai-decisions", "api-key"}},
      {"@opencode/ai/providers/vercel-ai-gateway/embeddings", PackageInfo{"vercel-ai-gateway", "openai-embeddings", "api-key"}},
      {"@opencode/ai/providers/vercel-ai-gateway/images", PackageInfo{"vercel-ai-gateway", "openai-images", "api-key"}},
      {"@opencode/ai/providers/vercel-ai-gateway/messages", PackageInfo{"vercel-ai-gateway", "messages", "api-key"}},
      {"@opencode/ai/providers/vercel-ai-gateway/responses", PackageInfo{"vercel-ai-gateway", "responses", "api-key"}},
      {"@opencode/ai/providers/volcengine/videos", PackageInfo{"volcengine", "seedance-video", "api-key"}},
      {"@opencode/ai/providers/xai", PackageInfo{"xai", "responses", "api-key"}},
      {"@opencode/ai/providers/xai/images", PackageInfo{"xai", "xai-images", "api-key"}},
      {"@opencode/ai/providers/xai/speech", PackageInfo{"xai", "xai-speech", "api-key"}},
      {"@opencode/ai/providers/xai/videos", PackageInfo{"xai", "xai-video", "api-key"}},
      {"@opencode/ai/providers/zai", PackageInfo{"zai", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/zai-coding-plan", PackageInfo{"zai-coding-plan", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/zai-coding-plan/chat", PackageInfo{"zai-coding-plan", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/zai-coding-plan/messages", PackageInfo{"zai-coding-plan", "messages", "api-key"}},
      {"@opencode/ai/providers/zai-coding-plan/responses", PackageInfo{"zai-coding-plan", "responses", "api-key"}},
      {"@opencode/ai/providers/zai/chat", PackageInfo{"zai", "chat-completions", "api-key"}},
      {"@opencode/ai/providers/zai/images", PackageInfo{"zai", "zai-images", "api-key"}},
  };
  return value;
}

const std::map<std::string, std::string> &aliasMap() {
  static const std::map<std::string, std::string> value = {
      {"@opencode/ai/providers/openai-compatible-responses",
       "@opencode/ai/providers/openai-compatible/responses"},
  };
  return value;
}

const std::set<std::string_view> &keylessAllowlist() {
  static const std::set<std::string_view> value = {
      "@opencode/ai/providers/anthropic",
      "@opencode/ai/providers/anthropic-compatible",
      "@opencode/ai/providers/baseten",
      "@opencode/ai/providers/cerebras",
      "@opencode/ai/providers/cloudflare-ai-gateway",
      "@opencode/ai/providers/cloudflare-workers-ai",
      "@opencode/ai/providers/deepinfra",
      "@opencode/ai/providers/deepseek",
      "@opencode/ai/providers/fireworks",
      "@opencode/ai/providers/google",
      "@opencode/ai/providers/google/interactions",
      "@opencode/ai/providers/groq",
      "@opencode/ai/providers/mistral",
      "@opencode/ai/providers/openai-compatible",
      "@opencode/ai/providers/openai-compatible/decisions",
      "@opencode/ai/providers/openai-compatible/transcriptions",
      "@opencode/ai/providers/openrouter",
      "@opencode/ai/providers/togetherai",
      "@opencode/ai/providers/vercel-ai-gateway",
      "@opencode/ai/providers/xai",
  };
  return value;
}

std::string resolveExact(std::string_view specifier) {
  const std::string key(specifier);
  const auto alias = aliasMap().find(key);
  if (alias != aliasMap().end()) return alias->second;
  return key;
}

}  // namespace

std::string packageName(std::string_view value) {
  if (value.starts_with(legacyScope)) {
    std::string out(value);
    out.replace(0, std::string_view("@opencode-ai/").size(), "@opencode/");
    return out;
  }
  if (!value.starts_with(aisdkPrefix)) return std::string(value);
  return std::string(value.substr(aisdkPrefix.size()));
}

const std::set<std::string> &aliases() {
  static const std::set<std::string> value = [] {
    std::set<std::string> out;
    for (const auto &[name, target] : aliasMap()) {
      (void)target;
      out.insert(name);
    }
    return out;
  }();
  return value;
}

const std::set<std::string> &all() {
  static const std::set<std::string> value = [] {
    std::set<std::string> out;
    for (const auto &[name, info] : packages()) {
      (void)info;
      out.insert(name);
    }
    for (const auto &name : aliases()) out.insert(name);
    return out;
  }();
  return value;
}

std::optional<PackageInfo> get(std::string_view specifier) {
  const auto found = packages().find(resolveExact(specifier));
  if (found == packages().end()) return std::nullopt;
  return found->second;
}

bool usesApiKeyAuth(const std::optional<std::string> &specifier) {
  if (!specifier) return false;
  const std::string name = packageName(*specifier);
  const auto spec = get(name);
  if (!spec || (spec->auth != "api-key" && spec->auth != "auth-token")) return false;
  if (spec->provider == "openai" || spec->provider == "azure") return true;
  return keylessAllowlist().contains(name);
}

std::string oauthTokenKey(std::string_view specifier) {
  if (specifier == "@opencode/ai/providers/google-vertex-messages") return "apiKey";
  const auto spec = get(specifier);
  if (!spec) return "apiKey";
  if (spec->auth == "auth-token") return "authToken";
  if (spec->auth == "access-token") return "accessToken";
  return "apiKey";
}

}  // namespace lazycode::ai::provider_package_metadata
