#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "protocol/simulation.hpp"
#include "protocol/simulation/image.hpp"
#include "protocol/simulation/terminal.hpp"

using namespace lazycode::protocol::simulation;
using lazycode::schema::decode;
using lazycode::schema::decodeSync;
using lazycode::schema::encode;

namespace {

Json handshakeParams() {
  return Json{
      {"client", Json{{"name", "opencode-drive"}, {"version", "test"}}},
      {"expectedRole", "ui"},
      {"offeredVersions", Json::array({1})},
      {"requiredCapabilities", Json::array({"ui.state"})},
      {"optionalCapabilities", Json::array({"ui.capture", "future.capability"})},
  };
}

Json registration() {
  return Json{
      {"name", "lookup"},
      {"description", "Look up a value"},
      {"inputSchema",
       Json{{"type", "object"},
            {"properties", Json{{"query", Json{{"type", "string"}}}}},
            {"required", Json::array({"query"})},
            {"additionalProperties", false}}},
      {"outputSchema", Json{{"type", "object"}}},
      {"permission", "lookup"},
      {"options", Json{{"codemode", false}}},
  };
}

Json attachRequest(const Json &tools, int id = 6) {
  return Json{{"jsonrpc", "2.0"}, {"id", id}, {"method", "tool.attach"},
              {"params", Json{{"tools", tools}}}};
}

}  // namespace

TEST_CASE("normalizes an omitted finish reason", "[protocol-simulation-protocol]") {
  const auto request = backend::decodeRequest(Json{
      {"jsonrpc", "2.0"}, {"id", 1}, {"method", "llm.finish"}, {"params", Json{{"id", "inv_1"}}}});
  REQUIRE(request.method == "llm.finish");
  REQUIRE(request.params == Json{{"id", "inv_1"}, {"reason", "stop"}});
}

TEST_CASE("decodes typed backend notifications", "[protocol-simulation-protocol]") {
  const auto notification = backend::decodeNotification(Json{
      {"jsonrpc", "2.0"},
      {"method", "tool.cancel"},
      {"params", Json{{"id", "tool_1"}, {"reason", "interrupted"}}},
  });
  REQUIRE(notification.method == "tool.cancel");
  REQUIRE(notification.params == Json{{"id", "tool_1"}, {"reason", "interrupted"}});
  REQUIRE_THROWS(backend::decodeNotification(Json{
      {"jsonrpc", "2.0"},
      {"method", "tool.cancel"},
      {"params", Json{{"id", "tool_1"}, {"reason", "unknown"}}},
  }));
}

TEST_CASE("requires exactly one JSON-RPC response outcome", "[protocol-simulation-protocol]") {
  const auto success = decode<json_rpc::Response>(
      Json{{"jsonrpc", "2.0"}, {"id", 1}, {"result", nullptr}});
  REQUIRE(success);
  REQUIRE(encode(*success) == Json{{"jsonrpc", "2.0"}, {"id", 1}, {"result", nullptr}});

  const auto failure = decode<json_rpc::Response>(Json{
      {"jsonrpc", "2.0"},
      {"id", 1},
      {"error", Json{{"code", -32600}, {"message", "Invalid request"}}},
  });
  REQUIRE(failure);
  REQUIRE(encode(*failure) == Json{{"jsonrpc", "2.0"},
                                   {"id", 1},
                                   {"error", Json{{"code", -32600}, {"message", "Invalid request"}}}});

  REQUIRE_THROWS(decodeSync<json_rpc::Response>(Json{{"jsonrpc", "2.0"}, {"id", 1}}));
  REQUIRE_THROWS(decodeSync<json_rpc::Response>(Json{
      {"jsonrpc", "2.0"},
      {"id", 1},
      {"result", nullptr},
      {"error", Json{{"code", -32600}, {"message", "Invalid request"}}},
  }));
}

TEST_CASE("decodes ui.matches text params", "[protocol-simulation-protocol]") {
  const auto request = frontend::decodeRequest(Json{
      {"jsonrpc", "2.0"}, {"id", 1}, {"method", "ui.matches"},
      {"params", Json{{"text", "OpenCode [ready].*"}}}});
  REQUIRE(request.method == "ui.matches");
  REQUIRE(request.params == Json{{"text", "OpenCode [ready].*"}});
  REQUIRE_THROWS(frontend::decodeRequest(Json{
      {"jsonrpc", "2.0"}, {"id", 1}, {"method", "ui.matches"},
      {"params", Json{{"pattern", "OpenCode.*"}}}}));
}

TEST_CASE("decodes semantic click identity", "[protocol-simulation-protocol]") {
  const Json semantic{{"id", "session.permission.action.once"},
                      {"instance", "permission-1"},
                      {"element", 12}};
  const auto request = frontend::decodeRequest(Json{
      {"jsonrpc", "2.0"},
      {"id", 1},
      {"method", "ui.click"},
      {"params", Json{{"target", 12}, {"x", 4}, {"y", 0}, {"semantic", semantic}}},
  });
  REQUIRE(request.method == "ui.click");
  REQUIRE(request.params->at("semantic") == semantic);
}

TEST_CASE("decodes semantic UI snapshots", "[protocol-simulation-protocol]") {
  const auto request = frontend::decodeRequest(
      Json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "ui.snapshot"}});
  REQUIRE(request.method == "ui.snapshot");

  const auto snapshot = decode<frontend::SemanticSnapshot>(Json{
      {"format", "opencode-ui-snapshot-v1"},
      {"nodes", Json::array({Json{{"id", "session.permission"},
                                  {"role", "dialog"},
                                  {"label", "Permission required"},
                                  {"element", 1},
                                  {"expanded", false}}})},
  });
  REQUIRE(snapshot);
  REQUIRE(snapshot->nodes.size() == 1);
  REQUIRE(snapshot->nodes[0].role == "dialog");
  REQUIRE(snapshot->nodes[0].expanded == std::optional<bool>(false));

  REQUIRE_THROWS(decodeSync<frontend::SemanticSnapshot>(Json{
      {"format", "opencode-ui-snapshot-v1"},
      {"nodes", Json::array({Json{{"id", ""}, {"role", "dialog"}, {"element", 0}}})},
  }));

  const std::vector<Json> invalidNodes = {
      Json::array({Json{{"id", "duplicate"}, {"role", "dialog"}, {"element", 1}},
                   Json{{"id", "duplicate"}, {"role", "option"}, {"element", 2}}}),
      Json::array({Json{{"id", "first"}, {"role", "dialog"}, {"element", 1}},
                   Json{{"id", "second"}, {"role", "option"}, {"element", 1}}}),
      Json::array({Json{{"id", "orphan"}, {"parent", "missing"}, {"role", "option"}, {"element", 1}}}),
      Json::array({Json{{"id", "first"}, {"parent", "second"}, {"role", "dialog"}, {"element", 1}},
                   Json{{"id", "second"}, {"parent", "first"}, {"role", "option"}, {"element", 2}}}),
  };
  for (const Json &nodes : invalidNodes) {
    REQUIRE_THROWS(decodeSync<frontend::SemanticSnapshot>(
        Json{{"format", "opencode-ui-snapshot-v1"}, {"nodes", nodes}}));
  }
}

TEST_CASE("decodes the simulated tool lifecycle", "[protocol-simulation-protocol]") {
  const Json tool = registration();
  const auto attach = backend::decodeRequest(attachRequest(Json::array({tool}), 1));
  REQUIRE(attach.method == "tool.attach");
  REQUIRE(attach.params == Json{{"tools", Json::array({tool})}});

  const auto update = backend::decodeRequest(Json{
      {"jsonrpc", "2.0"},
      {"id", 2},
      {"method", "tool.update"},
      {"params", Json{{"id", "tool_1"}, {"sequence", 0}, {"update", Json{{"phase", "searching"}}}}},
  });
  REQUIRE(update.method == "tool.update");

  const auto finish = backend::decodeRequest(Json{
      {"jsonrpc", "2.0"},
      {"id", 3},
      {"method", "tool.finish"},
      {"params",
       Json{{"id", "tool_1"},
            {"output", Json{{"structured", Json{{"answer", 42}}},
                            {"content", Json::array({Json{{"type", "text"}, {"text", "42"}}})}}}}},
  });
  REQUIRE(finish.method == "tool.finish");

  const auto fail = backend::decodeRequest(Json{
      {"jsonrpc", "2.0"},
      {"id", 4},
      {"method", "tool.fail"},
      {"params", Json{{"id", "tool_2"}, {"message", "lookup failed"}}},
  });
  REQUIRE(fail.method == "tool.fail");

  REQUIRE_THROWS(backend::decodeRequest(attachRequest(Json::array({tool, tool}), 5)));

  Json badName = tool;
  badName["name"] = "1lookup";
  Json badNamespace = tool;
  badNamespace["options"]["namespace"] = "bad group";
  Json reservedExecute = tool;
  reservedExecute["name"] = "execute";
  Json tooLongNamespace = tool;
  tooLongNamespace["options"]["namespace"] = std::string(64, 'a');
  for (const Json &invalid : {badName, badNamespace, reservedExecute, tooLongNamespace}) {
    REQUIRE_THROWS(backend::decodeRequest(attachRequest(Json::array({invalid}))));
  }

  Json dotted = registration();
  dotted["name"] = "b_c";
  dotted["options"] = Json{{"namespace", "a"}, {"codemode", false}};
  Json colliding = registration();
  colliding["name"] = "c";
  colliding["options"] = Json{{"namespace", "a.b"}, {"codemode", false}};
  REQUIRE_THROWS(backend::decodeRequest(attachRequest(Json::array({dotted, colliding}), 7)));
}

TEST_CASE("decodes through both endpoint request protocols", "[protocol-simulation-protocol]") {
  const Json request{{"jsonrpc", "2.0"},
                     {"id", 1},
                     {"method", "simulation.handshake"},
                     {"params", handshakeParams()}};
  const auto frontendRequest = frontend::decodeRequest(request);
  REQUIRE(frontendRequest.id == Json(1));
  REQUIRE(frontendRequest.method == "simulation.handshake");
  REQUIRE(frontendRequest.params == request["params"]);

  Json backendParams = handshakeParams();
  backendParams["expectedRole"] = "backend";
  Json backendJson = request;
  backendJson["params"] = backendParams;
  const auto backendRequest = backend::decodeRequest(backendJson);
  REQUIRE(backendRequest.method == "simulation.handshake");
  REQUIRE(backendRequest.params->at("expectedRole") == "backend");
}

TEST_CASE("rejects invalid version and capability declarations", "[protocol-simulation-protocol]") {
  const auto reject = [](Json params) {
    REQUIRE_THROWS(frontend::decodeRequest(Json{{"jsonrpc", "2.0"},
                                                {"id", 1},
                                                {"method", "simulation.handshake"},
                                                {"params", std::move(params)}}));
  };
  Json emptyVersions = handshakeParams();
  emptyVersions["offeredVersions"] = Json::array();
  reject(emptyVersions);

  Json duplicateCapabilities = handshakeParams();
  duplicateCapabilities["requiredCapabilities"] = Json::array({"ui.state", "ui.state"});
  reject(duplicateCapabilities);

  Json emptyCapability = handshakeParams();
  emptyCapability["optionalCapabilities"] = Json::array({""});
  reject(emptyCapability);
}

TEST_CASE("selects the protocol and advertises only installed capabilities",
          "[protocol-simulation-protocol]") {
  handshake::DispatchAction action;
  action.role = handshake::EndpointRole::ui;
  action.server = {"opencode", "test"};
  action.capabilities = frontend::capabilities();

  const auto params = decode<handshake::Params>(handshakeParams());
  REQUIRE(params);
  const auto response = handshake::dispatch(action, *params);
  REQUIRE(response);
  REQUIRE(response->protocolVersion == 1);
  REQUIRE(response->role == handshake::EndpointRole::ui);
  REQUIRE(response->server.name == "opencode");
  REQUIRE(response->server.version == "test");
  REQUIRE(response->capabilities == frontend::capabilities());
  REQUIRE(!response->surface);
}

TEST_CASE("rejects a role mismatch", "[protocol-simulation-protocol]") {
  handshake::DispatchAction action;
  action.role = handshake::EndpointRole::ui;
  action.server = {"opencode", "test"};
  action.capabilities = frontend::capabilities();

  handshake::Params params;
  params.client = {"opencode-drive", "test"};
  params.expectedRole = handshake::EndpointRole::backend;
  params.offeredVersions = {1};

  const auto result = handshake::dispatch(action, params);
  REQUIRE(!result);
  REQUIRE(std::holds_alternative<handshake::RoleMismatchError>(result.error()));
  const auto &error = std::get<handshake::RoleMismatchError>(result.error());
  REQUIRE(error.expected == handshake::EndpointRole::backend);
  REQUIRE(error.actual == handshake::EndpointRole::ui);
}

TEST_CASE("rejects unsupported protocol versions", "[protocol-simulation-protocol]") {
  handshake::DispatchAction action;
  action.role = handshake::EndpointRole::ui;
  action.server = {"opencode", "test"};
  action.capabilities = frontend::capabilities();

  handshake::Params params;
  params.client = {"opencode-drive", "test"};
  params.expectedRole = handshake::EndpointRole::ui;
  params.offeredVersions = {2};

  const auto result = handshake::dispatch(action, params);
  REQUIRE(!result);
  REQUIRE(std::holds_alternative<handshake::UnsupportedProtocolError>(result.error()));
  const auto &error = std::get<handshake::UnsupportedProtocolError>(result.error());
  REQUIRE(error.offered == std::vector<double>{2});
  REQUIRE(error.supported == std::vector<int>{1});
}

TEST_CASE("rejects a missing required capability but ignores missing optional capabilities",
          "[protocol-simulation-protocol]") {
  handshake::DispatchAction action;
  action.role = handshake::EndpointRole::ui;
  action.server = {"opencode", "test"};
  action.capabilities = frontend::capabilities();

  handshake::Params params;
  params.client = {"opencode-drive", "test"};
  params.expectedRole = handshake::EndpointRole::ui;
  params.offeredVersions = {1};
  params.requiredCapabilities = {"ui.state", "ui.future"};

  const auto failed = handshake::dispatch(action, params);
  REQUIRE(!failed);
  REQUIRE(std::holds_alternative<handshake::MissingCapabilityError>(failed.error()));
  REQUIRE(std::get<handshake::MissingCapabilityError>(failed.error()).missing ==
          std::vector<std::string>{"ui.future"});

  handshake::Params optional = params;
  optional.requiredCapabilities.clear();
  optional.optionalCapabilities = {"ui.future"};
  const auto resolved = handshake::dispatch(action, optional);
  REQUIRE(resolved);
  REQUIRE(resolved->capabilities == frontend::capabilities());
}

TEST_CASE("a handshake without a surface is a terminal", "[protocol-simulation-protocol]") {
  handshake::DispatchAction ui;
  ui.role = handshake::EndpointRole::ui;
  ui.server = {"opencode", "test"};
  ui.capabilities = frontend::capabilities();

  const auto params = decode<handshake::Params>(handshakeParams());
  REQUIRE(params);
  const auto response = handshake::dispatch(ui, *params);
  REQUIRE(response);
  REQUIRE(!response->surface);
  REQUIRE(handshake::surfaceOf(response->surface) == terminal::SURFACE);
  REQUIRE(terminal::SURFACE == "terminal");

  handshake::DispatchAction imageAction = ui;
  imageAction.capabilities = frontend::capabilities();
  imageAction.capabilities.insert(imageAction.capabilities.end(), image::capabilities().begin(),
                                 image::capabilities().end());
  imageAction.surface = std::string(image::SURFACE);
  const auto imageResponse = handshake::dispatch(imageAction, *params);
  REQUIRE(imageResponse);
  REQUIRE(handshake::surfaceOf(imageResponse->surface) == "image");
}

TEST_CASE("keeps surface captures out of the core protocol", "[protocol-simulation-protocol]") {
  for (const char *method : {"ui.capture", "ui.captureImage", "ui.recording.finish"}) {
    REQUIRE_THROWS(frontend::decodeRequest(
        Json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", method}}));
  }
  REQUIRE(std::find(frontend::capabilities().begin(), frontend::capabilities().end(), "ui.capture") ==
          frontend::capabilities().end());

  const auto terminalRequest =
      decodeSync<terminal::Request>(Json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "ui.capture"}});
  REQUIRE(terminalRequest.method == "ui.capture");
  REQUIRE_THROWS(decodeSync<terminal::Request>(
      Json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "ui.captureImage"}}));

  const auto imageRequest =
      decodeSync<image::Request>(Json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "ui.captureImage"}});
  REQUIRE(imageRequest.method == "ui.captureImage");
  REQUIRE_THROWS(decodeSync<image::Request>(
      Json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "ui.capture"}}));
}

TEST_CASE("decodes an image frame", "[protocol-simulation-protocol]") {
  const auto frame = decode<image::CapturedFrame>(Json{
      {"format", "png"}, {"width", 2}, {"height", 2}, {"scale", 2}, {"data", "iVBORw0KGgo="}});
  REQUIRE(frame);
  REQUIRE(frame->scale == 2);
  REQUIRE_THROWS(decodeSync<image::CapturedFrame>(Json{
      {"format", "png"}, {"width", 0}, {"height", 2}, {"scale", 2}, {"data", "iVBORw0KGgo="}}));
}

TEST_CASE("decodes native image recording finish", "[protocol-simulation-protocol]") {
  REQUIRE(std::find(image::capabilities().begin(), image::capabilities().end(),
                    "ui.recording.finish") != image::capabilities().end());
  const auto request = decodeSync<image::Request>(
      Json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "ui.recording.finish"}});
  REQUIRE(request.method == "ui.recording.finish");

  const auto onlyPath =
      decode<image::FinishRecordingResponse>(Json{{"path", "/tmp/out.mp4"}});
  REQUIRE(onlyPath);
  REQUIRE(onlyPath->path == "/tmp/out.mp4");
  REQUIRE(!onlyPath->durationMs);

  const auto withDuration = decode<image::FinishRecordingResponse>(
      Json{{"path", "/tmp/out.mp4"}, {"durationMs", 1250.5}});
  REQUIRE(withDuration);
  REQUIRE(withDuration->durationMs == std::optional<double>(1250.5));

  REQUIRE_THROWS(decodeSync<image::FinishRecordingResponse>(
      Json{{"path", "/tmp/out.mp4"}, {"durationMs", -1}}));
}
