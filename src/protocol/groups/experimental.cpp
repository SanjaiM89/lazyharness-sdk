#include "protocol/groups/experimental.hpp"

#include <utility>
#include <vector>

#include "protocol/groups/artifact.hpp"
#include "protocol/groups/automation.hpp"
#include "protocol/groups/blob.hpp"
#include "protocol/groups/experimental/browser_tunnel.hpp"
#include "protocol/groups/job.hpp"
#include "protocol/groups/location.hpp"
#include "protocol/groups/machine.hpp"
#include "protocol/groups/media.hpp"
#include "protocol/groups/persistent_pty.hpp"
#include "protocol/groups/push.hpp"
#include "protocol/groups/space.hpp"

namespace lazycode::protocol::groups {

Group makeExperimentalGroup() {
  Group group = makePersistentPtyGroup();
  group.name = "server.experimental";
  const auto add = [&group](std::vector<Route> routes) {
    for (Route &route : routes) group.routes.push_back(std::move(route));
  };
  add({mediaGetEndpoint()});
  add(blobEndpoints());
  add({browserTunnelEndpoint()});
  add(automationEndpoints());
  add(artifactEndpoints());
  add(jobEndpoints());
  add(machineEndpoints());
  add(pushEndpoints());
  add(spaceEndpoints());
  add({scratchEndpoint()});
  return group;
}

}  // namespace lazycode::protocol::groups
