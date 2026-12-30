#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "util/ai_http_client.hpp"

using namespace lazycode::util::ai_http_client;
namespace client_tls = lazycode::util::client_tls;

TEST_CASE("ai http client applies user agent and client certificate policy", "[ai-http-client]") {
  CHECK_FALSE(withoutBunTimeout().timeout);

  const Headers empty;
  CHECK(withUserAgent(empty, "opencode/1.2.3") == Headers{{"User-Agent", "opencode/1.2.3"}});

  const Headers custom{{"user-agent", "provider/1"}};
  CHECK(withUserAgent(custom, "opencode/1.2.3") == custom);

  const Headers mixedCase{{"User-Agent", "provider/2"}};
  CHECK(withUserAgent(mixedCase, "opencode/1.2.3") == mixedCase);

  const Headers emptyValue{{"USER-AGENT", ""}, {"accept", "application/json"}};
  CHECK(withUserAgent(emptyValue, "opencode/1.2.3") ==
        Headers{{"User-Agent", "opencode/1.2.3"}, {"accept", "application/json"}});

  CHECK(headerValue({{"Accept", "json"}}, "accept") == std::optional<std::string>{"json"});
  CHECK_FALSE(headerValue({{"Accept", "json"}}, "user-agent").has_value());

  const client_tls::Tls tls{"cert", "key", std::nullopt};

  const auto noCertificate =
      applyClientCertificate(std::nullopt, "https://api.test/v1", std::nullopt, client_tls::Runtime::Bun);
  CHECK(noCertificate.action == ClientCertificateAction::PassThrough);

  const auto insecure =
      applyClientCertificate(tls, "http://api.test/v1", std::nullopt, client_tls::Runtime::Bun);
  CHECK(insecure.action == ClientCertificateAction::PassThrough);

  const auto unsupported =
      applyClientCertificate(tls, "https://api.test/v1", std::nullopt, client_tls::Runtime::Workerd);
  CHECK(unsupported.action == ClientCertificateAction::Fail);
  CHECK(unsupported.error == "Client certificates aren't supported on this runtime");

  client_tls::NodeAgents agents;
  const auto node = applyClientCertificate(tls, "https://api.test/v1", std::nullopt, client_tls::Runtime::Node,
                                           &agents);
  CHECK(node.action == ClientCertificateAction::Execute);
  REQUIRE(node.sender.has_value());
  CHECK(node.sender->fetch == client_tls::Fetch::NodeUndici);
  CHECK(node.redirect == std::optional<std::string>{"error"});
  CHECK(agents.size() == 1);

  const auto manual = applyClientCertificate(tls, "https://api.test/v1", std::string("manual"),
                                             client_tls::Runtime::Bun);
  CHECK(manual.action == ClientCertificateAction::Execute);
  REQUIRE(manual.sender.has_value());
  CHECK(manual.sender->fetch == client_tls::Fetch::BunGlobal);
  CHECK(manual.redirect == std::optional<std::string>{"manual"});

  const auto follow = applyClientCertificate(tls, "https://api.test/v1", std::string("follow"),
                                             client_tls::Runtime::Bun);
  CHECK(follow.redirect == std::optional<std::string>{"error"});
}
