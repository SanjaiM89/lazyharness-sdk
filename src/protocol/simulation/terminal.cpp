#include "protocol/simulation/terminal.hpp"

#include "util/base64.hpp"

namespace lazycode::protocol::simulation::terminal {

const std::vector<handshake::Capability> &capabilities() {
  static const std::vector<handshake::Capability> value = {
      "ui.capture",
      // The frontend records its terminal output; ui.recording.finish returns the timeline.
      "ui.recording.finish",
      // The recording timeline includes pointer events, in cells.
      "ui.recording.pointer",
  };
  return value;
}

const RpcGroup &rpcs() {
  static const RpcGroup value = {
      {"ui.capture", std::nullopt, "Terminal.CapturedFrame"},
      {"ui.recording.finish", std::nullopt, "Terminal.RecordingFinish"},
  };
  return value;
}

}  // namespace lazycode::protocol::simulation::terminal

namespace lazycode::protocol::simulation::terminal {

Request decodeRequest(const Json &value) {
  return lazycode::schema::decodeValue<Request>(value);
}

}  // namespace lazycode::protocol::simulation::terminal

namespace lazycode::schema {

using namespace lazycode::protocol::simulation::terminal;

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
  if (out.method != "ui.capture" && out.method != "ui.recording.finish")
    fields.fail("method", "unknown terminal method");
  return out;
}

Json Codec<Request>::encode(const Request &value) {
  Json out = Json::object();
  out["jsonrpc"] = "2.0";
  if (value.id) out["id"] = *value.id;
  out["method"] = value.method;
  return out;
}

CapturedImage Codec<CapturedImage>::decode(const Json &value) {
  ObjectDecoder fields(value);
  CapturedImage out;
  out.x = fields.required<double>("x");
  out.y = fields.required<double>("y");
  out.width = fields.required<double>("width");
  out.height = fields.required<double>("height");
  out.pixelWidth = fields.required<double>("pixelWidth");
  out.pixelHeight = fields.required<double>("pixelHeight");
  out.rgba = fields.required<std::string>("rgba");
  if (!lazycode::util::isBase64(out.rgba)) fields.fail("rgba", "expected base64");
  return out;
}

Json Codec<CapturedImage>::encode(const CapturedImage &value) {
  return Json{{"x", value.x},       {"y", value.y},           {"width", value.width},
              {"height", value.height}, {"pixelWidth", value.pixelWidth}, {"pixelHeight", value.pixelHeight},
              {"rgba", value.rgba}};
}

Span Codec<Span>::decode(const Json &value) {
  ObjectDecoder fields(value);
  Span out;
  out.text = fields.required<std::string>("text");
  out.fg = fields.required<Color>("fg");
  out.bg = fields.required<Color>("bg");
  out.attributes = fields.required<double>("attributes");
  out.width = fields.required<double>("width");
  return out;
}

Json Codec<Span>::encode(const Span &value) {
  return Json{{"text", value.text}, {"fg", encodeValue(value.fg)}, {"bg", encodeValue(value.bg)},
              {"attributes", value.attributes}, {"width", value.width}};
}

Line Codec<Line>::decode(const Json &value) {
  ObjectDecoder fields(value);
  return Line{fields.required<std::vector<Span>>("spans")};
}

Json Codec<Line>::encode(const Line &value) {
  Json spans = Json::array();
  for (const Span &span : value.spans) spans.push_back(encodeValue(span));
  return Json{{"spans", std::move(spans)}};
}

CapturedFrame Codec<CapturedFrame>::decode(const Json &value) {
  ObjectDecoder fields(value);
  CapturedFrame out;
  out.cols = fields.required<double>("cols");
  out.rows = fields.required<double>("rows");
  out.cursor = fields.required<std::array<double, 2>>("cursor");
  out.lines = fields.required<std::vector<Line>>("lines");
  if (fields.has("images")) out.images = fields.required<std::vector<CapturedImage>>("images");
  return out;
}

Json Codec<CapturedFrame>::encode(const CapturedFrame &value) {
  Json out = Json::object();
  out["cols"] = value.cols;
  out["rows"] = value.rows;
  out["cursor"] = encodeValue(value.cursor);
  out["lines"] = Json::array();
  for (const Line &line : value.lines) out["lines"].push_back(encodeValue(line));
  if (value.images) {
    out["images"] = Json::array();
    for (const CapturedImage &image : *value.images) out["images"].push_back(encodeValue(image));
  }
  return out;
}

}  // namespace lazycode::schema
