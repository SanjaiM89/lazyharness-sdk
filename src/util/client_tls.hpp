#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace lazycode::util::client_tls {

// PEM client certificate and private key, with the passphrase of an encrypted key.
struct Tls {
  std::string cert;
  std::string key;
  std::optional<std::string> passphrase;

  bool operator==(const Tls &) const = default;
};

// A cached connection pool for one certificate. The native undici agent that
// presents the certificate is supplied by the host's transport binding.
class Dispatcher {
 public:
  virtual ~Dispatcher() = default;
};

struct Agent : Dispatcher {
  Tls tls;
  explicit Agent(Tls value) : tls(std::move(value)) {}
};

// The request fetch a sender pairs with its init options.
enum class Runtime { Node, Bun, Workerd };
enum class Fetch { NodeUndici, BunGlobal };

struct Sender {
  Fetch fetch = Fetch::NodeUndici;
  std::optional<std::shared_ptr<Dispatcher>> dispatcher;
  std::optional<Tls> tls;

  bool operator==(const Sender &) const = default;
};

// JSON.stringify([tls.cert, tls.key, tls.passphrase]); an absent passphrase
// serializes as null in the array.
std::string cacheKey(const Tls &tls);

// One Dispatcher per certificate key. The factory builds the native agent on
// first use and is not called again for a cached key.
class NodeAgents {
 public:
  using Factory = std::function<std::shared_ptr<Dispatcher>(const Tls &)>;

  explicit NodeAgents(Factory factory = {});
  Sender sender(const Tls &tls);
  std::size_t size() const { return agents_.size(); }

 private:
  Factory factory_;
  std::map<std::string, std::shared_ptr<Dispatcher>> agents_;
};

// The sender for the selected runtime. Node caches one agent per certificate;
// Bun passes the certificate per request; workerd has no sender.
std::optional<Sender> sender(Runtime runtime, const Tls &tls, NodeAgents *nodeAgents = nullptr);

std::optional<Sender> nodeSender(const Tls &tls, NodeAgents &agents);
std::optional<Sender> bunSender(const Tls &tls);
std::optional<Sender> workerdSender(const Tls &tls);

}  // namespace lazycode::util::client_tls
