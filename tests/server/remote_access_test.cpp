#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "server/remote_access.hpp"

namespace {

using lazycode::schema::config::Document;
using lazycode::schema::config::Entry;
using lazycode::schema::config::policy::Action;
using lazycode::schema::config::policy::Effect;
using lazycode::schema::config::policy::Statement;
using lazycode::server::remote_access::deniedMessage;
using lazycode::server::remote_access::remotePeer;
namespace mp = lazycode::schema::managed_policy;

}  // namespace

TEST_CASE("RemoteAccess identifies requests from other machines", "[server][remote-access]") {
  CHECK_FALSE(remotePeer(std::nullopt));
  CHECK_FALSE(remotePeer("127.0.0.1"));
  CHECK_FALSE(remotePeer("127.42.0.9"));
  CHECK_FALSE(remotePeer("::1"));
  CHECK_FALSE(remotePeer("::ffff:127.0.0.1"));
  CHECK_FALSE(remotePeer("::ffff:127.42.0.9"));

  CHECK(remotePeer("192.168.1.20"));
  CHECK(remotePeer("10.0.0.1"));
  CHECK(remotePeer("::1:2"));
  CHECK(remotePeer("::ffff:192.168.1.20"));
  CHECK(remotePeer(""));
}

TEST_CASE("RemoteAccess reads the server pair denial policy", "[server][remote-access]") {
  CHECK_FALSE(deniedMessage(std::vector<Entry>{}).has_value());

  const Document pending = Document{.info = {.policies = std::vector<Statement>{Statement{
                                       .action = Action::providerUse,
                                       .resource = "*",
                                       .effect = Effect::deny,
                                   }}}};
  CHECK_FALSE(deniedMessage(std::vector<Entry>{Entry{pending}}).has_value());

  const Document allowed = Document{.info = {.policies = std::vector<Statement>{Statement{
                                        .action = Action::experimentalServerPair,
                                        .resource = "*",
                                        .effect = Effect::allow,
                                    }}}};
  CHECK_FALSE(deniedMessage(std::vector<Entry>{Entry{allowed}}).has_value());

  const Document denied = Document{.info = {.policies = std::vector<Statement>{Statement{
                                       .action = Action::experimentalServerPair,
                                       .resource = "*",
                                       .effect = Effect::deny,
                                   }}}};
  CHECK(deniedMessage(std::vector<Entry>{Entry{denied}}) ==
        "Blocked by configuration policy: remote access is turned off");

  // Only a statement matching the "*" resource denies server-wide pairing.
  const Document narrow = Document{.info = {.policies = std::vector<Statement>{Statement{
                                       .action = Action::experimentalServerPair,
                                       .resource = "device:abc",
                                       .effect = Effect::deny,
                                   }}}};
  CHECK_FALSE(deniedMessage(std::vector<Entry>{Entry{narrow}}).has_value());

  // Earliest-loaded policy wins over a later allow.
  const std::vector<Entry> entries{Entry{denied}, Entry{allowed}};
  CHECK(deniedMessage(entries) == "Blocked by configuration policy: remote access is turned off");

  const mp::Document orgDenied{
      .document = denied,
      .integration = true,
      .organization = "Acme",
  };
  CHECK(deniedMessage(std::vector<mp::Document>{orgDenied}) ==
        "Blocked by Acme's policy: remote access is turned off");
}
