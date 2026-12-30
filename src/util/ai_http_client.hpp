#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "util/client_tls.hpp"

namespace lazycode::util::ai_http_client {

using Headers = std::map<std::string, std::string>;

// Case-insensitive request header lookup, matching the Effect Headers index.
std::optional<std::string> headerValue(const Headers &headers, std::string_view name);

// Adds the application User-Agent unless the request already sets a non-empty
// User-Agent under any capitalization.
Headers withUserAgent(Headers headers, std::string_view userAgent);

// Bun's fetch ends a request after five quiet minutes, so the AI client
// provides RequestInit timeout: false for its requests.
struct RequestInit {
  bool timeout = false;
};

RequestInit withoutBunTimeout();

inline constexpr std::string_view clientCertificateUnsupported =
    "Client certificates aren't supported on this runtime";

enum class ClientCertificateAction { PassThrough, Fail, Execute };

struct ClientCertificateDecision {
  ClientCertificateAction action = ClientCertificateAction::PassThrough;
  std::optional<client_tls::Sender> sender;
  std::optional<std::string> redirect;
  std::string error;

  bool operator==(const ClientCertificateDecision &) const = default;
};

// Decides how an AI request presents the provider's client certificate:
// only HTTPS requests with a configured TLS certificate change; a runtime
// without a sender fails with the transport error; otherwise the sender init
// is applied and redirects become "error" unless the request asked for
// "manual" (a followed redirect would present the certificate elsewhere).
ClientCertificateDecision applyClientCertificate(const std::optional<client_tls::Tls> &tls, std::string_view url,
                                                 const std::optional<std::string> &existingRedirect,
                                                 client_tls::Runtime runtime,
                                                 client_tls::NodeAgents *nodeAgents = nullptr);

}  // namespace lazycode::util::ai_http_client
