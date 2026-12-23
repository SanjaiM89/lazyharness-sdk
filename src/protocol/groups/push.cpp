#include "protocol/groups/push.hpp"

namespace lazycode::protocol::groups {

namespace {

constexpr std::string_view EXPERIMENTAL = "Experimental: may change without compatibility guarantees.";

std::string described(const std::string &description) { return description + " " + std::string(EXPERIMENTAL); }

Route pushRoute(Method method, const std::string &path, const std::string &identifier, const std::string &summary,
                const std::string &description) {
  return Route{
      .method = method,
      .path = path,
      .operationId = "experimental.push." + identifier,
      .summary = summary,
      .description = described(description),
      .tags = {"experimental"},
  };
}

}  // namespace

std::vector<Route> pushEndpoints() {
  std::vector<Route> out;
  out.push_back(pushRoute(Method::get, "/api/experimental/push", "get", "Get push settings",
                          "List the registered phones with their choices, bells and pauses, the server-wide "
                          "pause and the shared session bells. Never returns callback URLs or keys."));
  out.back().success = "{ data: Push.Info }";

  out.push_back(pushRoute(Method::put, "/api/experimental/push/device/:deviceID", "device.register",
                          "Register a phone",
                          "Register or renew a phone's relay callback URL and public key, and answer with the "
                          "server's public key for it. Keeps the phone's pause, session bells and, unless given, "
                          "its level."));
  out.back().params = {{"deviceID", "Push.DeviceID"}};
  out.back().requestBody = "Push.Register";
  out.back().success = "{ data: Push.Registered }";
  out.back().errors = {"InvalidRequestError"};

  out.push_back(pushRoute(Method::delete_, "/api/experimental/push/device/:deviceID", "device.remove",
                          "Remove a phone", "Stop sending notifications to a phone."));
  out.back().params = {{"deviceID", "Push.DeviceID"}};

  out.push_back(pushRoute(Method::patch, "/api/experimental/push/device/:deviceID", "device.update",
                          "Update a phone",
                          "Pause or resume notifications to one phone, or change the level it gets by default."));
  out.back().params = {{"deviceID", "Push.DeviceID"}};
  out.back().requestBody = "Push.DevicePatch";
  out.back().success = "{ data: Push.Device }";
  out.back().errors = {"PushDeviceNotFoundError"};

  out.push_back(pushRoute(Method::put, "/api/experimental/push/device/:deviceID/session/:sessionID",
                          "device.session.set", "Set a phone's session bell",
                          "Choose what one phone gets for one session."));
  out.back().params = {{"deviceID", "Push.DeviceID"}, {"sessionID", "Session.ID"}};
  out.back().requestBody = "Push.Bell";
  out.back().success = "{ data: Push.Bell }";
  out.back().errors = {"InvalidRequestError", "PushDeviceNotFoundError"};

  out.push_back(pushRoute(Method::delete_, "/api/experimental/push/device/:deviceID/session/:sessionID",
                          "device.session.remove", "Clear a phone's session bell",
                          "Let one phone follow the shared bell or its default for one session again."));
  out.back().params = {{"deviceID", "Push.DeviceID"}, {"sessionID", "Session.ID"}};
  out.back().errors = {"PushDeviceNotFoundError"};

  out.push_back(pushRoute(Method::put, "/api/experimental/push/session/:sessionID", "session.set",
                          "Set a session bell", "Choose what every phone gets for one session."));
  out.back().params = {{"sessionID", "Session.ID"}};
  out.back().requestBody = "Push.Bell";
  out.back().success = "{ data: Push.Bell }";
  out.back().errors = {"InvalidRequestError"};

  out.push_back(pushRoute(Method::delete_, "/api/experimental/push/session/:sessionID", "session.remove",
                          "Clear a session bell",
                          "Let every phone follow its default for one session again."));
  out.back().params = {{"sessionID", "Session.ID"}};

  out.push_back(pushRoute(Method::put, "/api/experimental/push/settings", "settings.set", "Pause all notifications",
                          "Pause or resume notifications to every phone."));
  out.back().requestBody = "Push.Settings";
  out.back().success = "{ data: Push.Settings }";
  out.back().errors = {"InvalidRequestError"};
  return out;
}

}  // namespace lazycode::protocol::groups
