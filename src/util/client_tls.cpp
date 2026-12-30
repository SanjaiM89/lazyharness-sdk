#include "util/client_tls.hpp"

#include <nlohmann/json.hpp>

namespace lazycode::util::client_tls {

std::string cacheKey(const Tls &tls) {
  nlohmann::json key = nlohmann::json::array();
  key.push_back(tls.cert);
  key.push_back(tls.key);
  if (tls.passphrase) {
    key.push_back(*tls.passphrase);
  } else {
    key.push_back(nullptr);
  }
  return key.dump();
}

NodeAgents::NodeAgents(Factory factory) : factory_(std::move(factory)) {
  if (!factory_) {
    factory_ = [](const Tls &tls) -> std::shared_ptr<Dispatcher> { return std::make_shared<Agent>(tls); };
  }
}

Sender NodeAgents::sender(const Tls &tls) {
  const std::string key = cacheKey(tls);
  auto found = agents_.find(key);
  if (found == agents_.end()) {
    found = agents_.emplace(key, factory_(tls)).first;
  }
  return Sender{Fetch::NodeUndici, found->second, std::nullopt};
}

std::optional<Sender> nodeSender(const Tls &tls, NodeAgents &agents) { return agents.sender(tls); }

std::optional<Sender> bunSender(const Tls &tls) { return Sender{Fetch::BunGlobal, std::nullopt, tls}; }

std::optional<Sender> workerdSender(const Tls &tls) {
  (void)tls;
  return std::nullopt;
}

std::optional<Sender> sender(Runtime runtime, const Tls &tls, NodeAgents *nodeAgents) {
  switch (runtime) {
    case Runtime::Node: {
      static NodeAgents defaultAgents;
      return nodeSender(tls, nodeAgents ? *nodeAgents : defaultAgents);
    }
    case Runtime::Bun:
      return bunSender(tls);
    case Runtime::Workerd:
      return workerdSender(tls);
  }
  return std::nullopt;
}

}  // namespace lazycode::util::client_tls
