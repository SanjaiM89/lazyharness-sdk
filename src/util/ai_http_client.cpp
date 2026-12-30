#include "util/ai_http_client.hpp"

#include <cctype>

namespace lazycode::util::ai_http_client {

namespace {

std::string lowerAscii(std::string_view value) {
  std::string out;
  out.reserve(value.size());
  for (const char character : value) {
    out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
  }
  return out;
}

}  // namespace

std::optional<std::string> headerValue(const Headers &headers, std::string_view name) {
  const std::string lowered = lowerAscii(name);
  for (const auto &[key, value] : headers) {
    if (lowerAscii(key) == lowered) return value;
  }
  return std::nullopt;
}

Headers withUserAgent(Headers headers, std::string_view userAgent) {
  const auto existing = headerValue(headers, "user-agent");
  if (existing && !existing->empty()) return headers;
  for (auto iterator = headers.begin(); iterator != headers.end();) {
    if (lowerAscii(iterator->first) == "user-agent") {
      iterator = headers.erase(iterator);
    } else {
      ++iterator;
    }
  }
  headers.emplace("User-Agent", std::string(userAgent));
  return headers;
}

RequestInit withoutBunTimeout() { return RequestInit{false}; }

ClientCertificateDecision applyClientCertificate(const std::optional<client_tls::Tls> &tls, std::string_view url,
                                                 const std::optional<std::string> &existingRedirect,
                                                 client_tls::Runtime runtime,
                                                 client_tls::NodeAgents *nodeAgents) {
  if (!tls || !url.starts_with("https:")) return ClientCertificateDecision{};
  const auto sender = client_tls::sender(runtime, *tls, nodeAgents);
  if (!sender) {
    ClientCertificateDecision decision;
    decision.action = ClientCertificateAction::Fail;
    decision.error = std::string(clientCertificateUnsupported);
    return decision;
  }
  ClientCertificateDecision decision;
  decision.action = ClientCertificateAction::Execute;
  decision.sender = *sender;
  decision.redirect = existingRedirect == std::optional<std::string>("manual") ? "manual" : "error";
  return decision;
}

}  // namespace lazycode::util::ai_http_client
