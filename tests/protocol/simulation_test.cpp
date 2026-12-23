#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "protocol/simulation.hpp"
#include "protocol/simulation/image.hpp"
#include "protocol/simulation/terminal.hpp"

using namespace lazycode::protocol::simulation;
using lazycode::schema::decode;
using lazycode::schema::encode;

TEST_CASE("JSON-RPC requests decode and encode", "[protocol-simulation]") {
  const auto request = decode<json_rpc::Request>(Json{{"jsonrpc", "2.0"}, {"id", 7}, {"method", "ui.state"}});
  REQUIRE(request);
  REQUIRE(request->id == Json(7));
  REQUIRE(request->method == "ui.state");
  REQUIRE(!request->params);
  REQUIRE(encode(*request) == Json{{"jsonrpc", "2.0"}, {"id", 7}, {"method", "ui.state"}});
  REQUIRE(!decode<json_rpc::Request>(Json{{"jsonrpc", "1.0"}, {"method", "x"}}));
  REQUIRE(!decode<json_rpc::Request>(Json{{"jsonrpc", "2.0"}}));
  REQUIRE(!decode<json_rpc::Request>(Json{{"jsonrpc", "2.0"}, {"id", Json::array()}, {"method", "x"}}));
}

TEST_CASE("JSON-RPC responses follow the request id", "[protocol-simulation]") {
  REQUIRE(!json_rpc::success(std::nullopt, Json(1)));
  const auto response = json_rpc::success(Json("a"), Json(1));
  REQUIRE(response);
  REQUIRE(encode(*response) == Json{{"jsonrpc", "2.0"}, {"id", "a"}, {"result", 1}});

  const auto failed = json_rpc::failure(std::nullopt, "boom");
  REQUIRE(failed.id == Json(nullptr));
  REQUIRE(failed.error.code == -32000);
  REQUIRE(encode(json_rpc::Response{failed}) ==
          Json{{"jsonrpc", "2.0"},
               {"id", nullptr},
               {"error", Json{{"code", -32000}, {"message", "boom"}}}});

  const auto decoded = decode<json_rpc::Response>(Json{
      {"jsonrpc", "2.0"},
      {"id", 1},
      {"error", Json{{"code", 5}, {"message", "x"}, {"data", Json::array()}}},
  });
  REQUIRE(decoded);
  REQUIRE(std::holds_alternative<json_rpc::FailureResponse>(*decoded));
  REQUIRE(std::get<json_rpc::FailureResponse>(*decoded).error.data == Json::array());
  REQUIRE(!decode<json_rpc::Response>(Json{{"jsonrpc", "2.0"}, {"id", 1}}));
}

TEST_CASE("handshake dispatch answers or reports why not", "[protocol-simulation]") {
  handshake::DispatchAction action;
  action.role = handshake::EndpointRole::ui;
  action.server = {"sim-server", "1.0"};
  action.capabilities = {"ui.type", "ui.state"};

  handshake::Params params;
  params.client = {"client", "2.0"};
  params.expectedRole = handshake::EndpointRole::ui;
  params.offeredVersions = {1};

  const auto response = handshake::dispatch(action, params);
  REQUIRE(response);
  REQUIRE(response->protocolVersion == 1);
  REQUIRE(response->role == handshake::EndpointRole::ui);
  REQUIRE(response->server.name == "sim-server");
  REQUIRE(response->capabilities == std::vector<std::string>{"ui.state", "ui.type"});
  REQUIRE(!response->surface);

  handshake::Params wrongRole = params;
  wrongRole.expectedRole = handshake::EndpointRole::backend;
  const auto mismatch = handshake::dispatch(action, wrongRole);
  REQUIRE(!mismatch);
  REQUIRE(std::holds_alternative<handshake::RoleMismatchError>(mismatch.error()));
  REQUIRE(std::get<handshake::RoleMismatchError>(mismatch.error()).message ==
          "Expected simulation endpoint role backend, received ui");

  handshake::Params wrongVersion = params;
  wrongVersion.offeredVersions = {2};
  const auto unsupported = handshake::dispatch(action, wrongVersion);
  REQUIRE(!unsupported);
  REQUIRE(std::holds_alternative<handshake::UnsupportedProtocolError>(unsupported.error()));

  handshake::Params missing = params;
  missing.requiredCapabilities = {"ui.type", "ui.capture"};
  const auto lacking = handshake::dispatch(action, missing);
  REQUIRE(!lacking);
  REQUIRE(std::holds_alternative<handshake::MissingCapabilityError>(lacking.error()));
  REQUIRE(std::get<handshake::MissingCapabilityError>(lacking.error()).missing ==
          std::vector<std::string>{"ui.capture"});
}

TEST_CASE("handshake params validate and round-trip", "[protocol-simulation]") {
  const Json valid{{"client", Json{{"name", "c"}, {"version", "1"}}},
                   {"expectedRole", "ui"},
                   {"offeredVersions", Json::array({1})},
                   {"requiredCapabilities", Json::array()},
                   {"optionalCapabilities", Json::array()}};
  const auto params = decode<handshake::Params>(valid);
  REQUIRE(params);
  REQUIRE(encode(*params) == valid);

  Json emptyVersions = valid;
  emptyVersions["offeredVersions"] = Json::array();
  REQUIRE(!decode<handshake::Params>(emptyVersions));

  Json duplicateVersions = valid;
  duplicateVersions["offeredVersions"] = Json::array({1, 1});
  REQUIRE(!decode<handshake::Params>(duplicateVersions));

  Json badRole = valid;
  badRole["expectedRole"] = "sideways";
  REQUIRE(!decode<handshake::Params>(badRole));

  Json duplicateCapabilities = valid;
  duplicateCapabilities["requiredCapabilities"] = Json::array({"ui.type", "ui.type"});
  REQUIRE(!decode<handshake::Params>(duplicateCapabilities));
}

TEST_CASE("handshake responses round-trip and surfaces default to terminal", "[protocol-simulation]") {
  REQUIRE(handshake::surfaceOf(std::nullopt) == "terminal");
  REQUIRE(handshake::surfaceOf(std::string("image")) == "image");
  REQUIRE(handshake::DEFAULT_SURFACE == "terminal");

  const handshake::Response response{1, handshake::EndpointRole::backend, {"s", "2"}, {"llm.attach"}, "image"};
  const Json encoded = encode(response);
  REQUIRE(encoded == Json{{"protocolVersion", 1},
                          {"role", "backend"},
                          {"server", Json{{"name", "s"}, {"version", "2"}}},
                          {"capabilities", Json::array({"llm.attach"})},
                          {"surface", "image"}});
  REQUIRE(decode<handshake::Response>(encoded).value() == response);
  REQUIRE(!decode<handshake::Response>(Json{{"protocolVersion", 1},
                                            {"role", "ui"},
                                            {"server", Json{{"name", "s"}, {"version", "2"}}},
                                            {"capabilities", Json::array({"a", "a"})}}));
}

TEST_CASE("frontend actions encode and decode", "[protocol-simulation]") {
  const frontend::Action typed = frontend::TypeAction{"hi"};
  REQUIRE(encode(typed) == Json{{"type", "ui.type"}, {"text", "hi"}});
  const auto decoded = decode<frontend::Action>(
      Json{{"type", "ui.mouse"},
           {"params", Json{{"action", "scroll"}, {"x", 1}, {"y", 2}, {"direction", "down"}}}});
  REQUIRE(decoded);
  REQUIRE(std::holds_alternative<frontend::MouseAction>(*decoded));
  REQUIRE(std::get<frontend::MouseAction>(*decoded).params.direction == "down");
  REQUIRE(encode(*decoded) == Json{{"type", "ui.mouse"},
                                   {"params", Json{{"action", "scroll"}, {"x", 1}, {"y", 2}, {"direction", "down"}}}});
  REQUIRE(!decode<frontend::Action>(
      Json{{"type", "ui.mouse"}, {"params", Json{{"action", "scroll"}, {"x", 1}, {"y", 2}}}}));
  REQUIRE(!decode<frontend::Action>(Json{{"type", "ui.unknown"}}));
  REQUIRE(!decode<frontend::MouseParams>(Json{{"action", "move"}, {"x", -1}, {"y", 0}}));
}

TEST_CASE("semantic snapshots validate their node graph", "[protocol-simulation]") {
  const auto node = [](const std::string &id, double element, std::optional<std::string> parent = std::nullopt) {
    frontend::SemanticNode out;
    out.id = id;
    out.element = element;
    out.parent = parent;
    out.role = "button";
    return out;
  };
  REQUIRE(!frontend::validateSemanticNodes({node("a", 1), node("b", 2, "a")}));
  REQUIRE(frontend::validateSemanticNodes({node("a", 1), node("a", 2)}).has_value());
  REQUIRE(frontend::validateSemanticNodes({node("a", 1), node("b", 1)}).has_value());
  REQUIRE(frontend::validateSemanticNodes({node("a", 1, "missing")}).has_value());
  REQUIRE(frontend::validateSemanticNodes({node("a", 1, "b"), node("b", 2, "a")}).has_value());

  const Json encoded{
      {"format", "opencode-ui-snapshot-v1"},
      {"nodes", Json::array({Json{{"id", "a"}, {"role", "button"}, {"element", 1}}})}};
  REQUIRE(decode<frontend::SemanticSnapshot>(encoded));
  REQUIRE(!decode<frontend::SemanticSnapshot>(Json{{"format", "wrong"}, {"nodes", Json::array()}}));
  REQUIRE(!decode<frontend::SemanticSnapshot>(
      Json{{"format", "opencode-ui-snapshot-v1"},
           {"nodes", Json::array({Json{{"id", "a"}, {"role", "button"}, {"element", 1}},
                                  Json{{"id", "b"}, {"role", "button"}, {"element", 1}}})}}));
}

TEST_CASE("frontend requests dispatch on their method", "[protocol-simulation]") {
  const frontend::Request request = frontend::decodeRequest(
      Json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "ui.press"}, {"params", Json{{"key", "Enter"}}}});
  REQUIRE(request.method == "ui.press");
  REQUIRE(request.params == Json{{"key", "Enter"}});
  REQUIRE(frontend::decodeRequest(
              Json{{"jsonrpc", "2.0"}, {"method", "ui.resize"}, {"params", Json{{"cols", 80}, {"rows", 24}}}})
              .params == Json{{"cols", 80}, {"rows", 24}});
  REQUIRE_THROWS(frontend::decodeRequest(Json{{"jsonrpc", "2.0"}, {"method", "ui.unknown"}}));
  REQUIRE_THROWS(frontend::decodeRequest(Json{{"jsonrpc", "2.0"}, {"method", "ui.press"}}));
}

TEST_CASE("backend tool registrations validate their exposed names", "[protocol-simulation]") {
  backend::ToolRegistration tool;
  tool.name = "read";
  tool.description = "Read a file";
  tool.inputSchema = {{"type", "object"}};
  REQUIRE(backend::exposedToolName(tool) == "read");
  tool.options = backend::ToolRegistration::Options{"fs.ops", std::nullopt};
  REQUIRE(backend::exposedToolName(tool) == "fs_ops_read");

  const Json encoded = encode(tool);
  REQUIRE(decode<backend::ToolRegistration>(encoded).value() == tool);

  Json unsafe = encoded;
  unsafe["name"] = "9bad";
  REQUIRE(!decode<backend::ToolRegistration>(unsafe));

  Json badNamespace = encoded;
  badNamespace["options"]["namespace"] = "good.9bad";
  REQUIRE(!decode<backend::ToolRegistration>(badNamespace));

  REQUIRE(decode<backend::ToolAttachParams>(Json{{"tools", Json::array({encoded})}}));
  REQUIRE(!decode<backend::ToolAttachParams>(Json{{"tools", Json::array({encoded, encoded})}}));
}


TEST_CASE("backend finish reasons default to stop", "[protocol-simulation]") {
  const auto params = decode<backend::FinishParams>(Json{{"id", "x"}});
  REQUIRE(params);
  REQUIRE(params->reason == backend::FinishReason::stop);
  REQUIRE(encode(*params) == Json{{"id", "x"}, {"reason", "stop"}});
  REQUIRE(!decode<backend::FinishParams>(Json{{"id", "x"}, {"reason", "sideways"}}));
}

TEST_CASE("backend requests and notifications dispatch on their method", "[protocol-simulation]") {
  const backend::Request chunk = backend::decodeRequest(
      Json{{"jsonrpc", "2.0"},
           {"id", 1},
           {"method", "llm.chunk"},
           {"params", Json{{"id", "x"}, {"items", Json::array({Json{{"type", "textDelta"}, {"text", "hi"}}})}}}});
  REQUIRE(chunk.method == "llm.chunk");
  REQUIRE(chunk.params ==
          Json{{"id", "x"}, {"items", Json::array({Json{{"type", "textDelta"}, {"text", "hi"}}})}});
  REQUIRE_THROWS(backend::decodeRequest(
      Json{{"jsonrpc", "2.0"},
           {"method", "tool.attach"},
           {"params", Json{{"tools", Json::array({Json{{"name", "9bad"},
                                                     {"description", "d"},
                                                     {"inputSchema", Json::object()}}})}}}}));

  const backend::Notification notification = backend::decodeNotification(
      Json{{"jsonrpc", "2.0"}, {"method", "tool.cancel"}, {"params", Json{{"id", "t1"}, {"reason", "interrupted"}}}});
  REQUIRE(notification.method == "tool.cancel");
  REQUIRE_THROWS(backend::decodeNotification(Json{{"jsonrpc", "2.0"}, {"method", "nope"}}));
}

TEST_CASE("surface frames round-trip", "[protocol-simulation]") {
  namespace simulation = lazycode::protocol::simulation;
  const simulation::image::CapturedFrame imageFrame{"png", 2, 1, 2.0, "AQID"};
  REQUIRE(decode<simulation::image::CapturedFrame>(encode(imageFrame)).value() == imageFrame);
  REQUIRE(!decode<simulation::image::CapturedFrame>(
      Json{{"format", "jpeg"}, {"width", 2}, {"height", 1}, {"scale", 1}, {"data", "AQID"}}));
  REQUIRE(!decode<simulation::image::CapturedFrame>(
      Json{{"format", "png"}, {"width", 0}, {"height", 1}, {"scale", 1}, {"data", "AQID"}}));

  simulation::terminal::CapturedFrame terminalFrame;
  terminalFrame.cols = 2;
  terminalFrame.rows = 1;
  terminalFrame.cursor = {1, 0};
  terminalFrame.lines = {simulation::terminal::Line{
      {simulation::terminal::Span{"hi", simulation::terminal::Color{1, 2, 3, 4},
                                 simulation::terminal::Color{0, 0, 0, 1}, 0, 2}}}};
  REQUIRE(decode<simulation::terminal::CapturedFrame>(encode(terminalFrame)).value() == terminalFrame);

  REQUIRE(simulation::image::SURFACE == "image");
  REQUIRE(simulation::terminal::SURFACE == "terminal");
  REQUIRE(simulation::image::rpcs().size() == 2);
  REQUIRE(simulation::terminal::rpcs().size() == 2);
  REQUIRE(simulation::uiRpcs().size() == 12);
  REQUIRE(simulation::backendRpcs().size() == 10);
}
