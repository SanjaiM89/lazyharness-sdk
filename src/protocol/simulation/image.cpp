#include "protocol/simulation/image.hpp"

#include "util/base64.hpp"

namespace lazycode::protocol::simulation::image {

const std::vector<handshake::Capability> &capabilities() {
  static const std::vector<handshake::Capability> value = {
      "ui.captureImage",
      // Native image recording; ui.recording.finish finishes it and returns the encoded MP4.
      "ui.recording.finish",
  };
  return value;
}

const RpcGroup &rpcs() {
  static const RpcGroup value = {
      {"ui.captureImage", std::nullopt, "Image.CapturedFrame"},
      {std::string(FINISH_RECORDING_METHOD), std::nullopt, "Image.FinishRecordingResponse"},
  };
  return value;
}

}  // namespace lazycode::protocol::simulation::image

namespace lazycode::protocol::simulation::image {

Request decodeRequest(const Json &value) {
  return lazycode::schema::decodeValue<Request>(value);
}

}  // namespace lazycode::protocol::simulation::image

namespace lazycode::schema {

using namespace lazycode::protocol::simulation::image;

Request Codec<Request>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string version = fields.required<std::string>("jsonrpc");
  if (version != "2.0") fields.fail("jsonrpc", "expected 2.0");
  Request out;
  if (fields.has("id")) {
    const Json id = fields.value()["id"];
    if (!lazycode::protocol::simulation::json_rpc::isValidId(id)) fields.fail("id", "expected a string, number or null");
    out.id = id;
  }
  out.method = fields.required<std::string>("method");
  if (out.method != "ui.captureImage" && out.method != std::string(FINISH_RECORDING_METHOD))
    fields.fail("method", "unknown image method");
  return out;
}

Json Codec<Request>::encode(const Request &value) {
  Json out = Json::object();
  out["jsonrpc"] = "2.0";
  if (value.id) out["id"] = *value.id;
  out["method"] = value.method;
  return out;
}

CapturedFrame Codec<CapturedFrame>::decode(const Json &value) {
  ObjectDecoder fields(value);
  CapturedFrame out;
  out.format = fields.required<std::string>("format");
  if (out.format != "png") fields.fail("format", "expected png");
  out.width = fields.required<int>("width");
  if (out.width <= 0) fields.fail("width", "expected a positive integer");
  out.height = fields.required<int>("height");
  if (out.height <= 0) fields.fail("height", "expected a positive integer");
  out.scale = fields.required<double>("scale");
  if (out.scale <= 0) fields.fail("scale", "expected a positive number");
  out.data = fields.required<std::string>("data");
  if (!lazycode::util::isBase64(out.data)) fields.fail("data", "expected base64");
  return out;
}

Json Codec<CapturedFrame>::encode(const CapturedFrame &value) {
  Json out = Json::object();
  out["format"] = value.format;
  out["width"] = value.width;
  out["height"] = value.height;
  out["scale"] = value.scale;
  out["data"] = value.data;
  return out;
}

FinishRecordingResponse Codec<FinishRecordingResponse>::decode(const Json &value) {
  ObjectDecoder fields(value);
  FinishRecordingResponse out;
  out.path = fields.required<std::string>("path");
  out.durationMs = fields.optional<double>("durationMs");
  if (out.durationMs && *out.durationMs < 0) fields.fail("durationMs", "expected a non-negative number");
  return out;
}

Json Codec<FinishRecordingResponse>::encode(const FinishRecordingResponse &value) {
  Json out = Json::object();
  out["path"] = value.path;
  put(out, "durationMs", value.durationMs);
  return out;
}

}  // namespace lazycode::schema
