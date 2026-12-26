#include "simulation/recording.hpp"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <string_view>

#include "util/base64.hpp"

namespace lazycode::simulation::recording {

namespace {

OrderedJson numberJson(double value) {
  if (std::isfinite(value) && std::floor(value) == value && value >= -9007199254740992.0 &&
      value <= 9007199254740992.0) {
    return static_cast<std::int64_t>(value);
  }
  return value;
}

const Json &expectObject(const Json &value) {
  if (!value.is_object()) throw std::runtime_error("expected object");
  return value;
}

template <class T>
T required(const Json &object, const char *key) {
  const auto it = object.find(key);
  if (it == object.end()) throw std::runtime_error(std::string("missing field: ") + key);
  return it->get<T>();
}

std::string requiredString(const Json &object, const char *key) {
  const auto it = object.find(key);
  if (it == object.end() || !it->is_string()) throw std::runtime_error(std::string("expected string: ") + key);
  return it->get<std::string>();
}

double requiredNumber(const Json &object, const char *key) {
  const auto it = object.find(key);
  if (it == object.end() || !it->is_number()) throw std::runtime_error(std::string("expected number: ") + key);
  return it->get<double>();
}

std::string requiredLiteral(const Json &object, const char *key, std::string_view expected) {
  const std::string actual = requiredString(object, key);
  if (actual != expected) throw std::runtime_error(std::string("unexpected literal: ") + key);
  return actual;
}

double defaultClock() {
  using namespace std::chrono;
  return static_cast<double>(duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count()) / 1000.0;
}

bool writeLine(std::ofstream &stream, const nlohmann::ordered_json &value) {
  stream << value.dump() << '\n';
  return stream.good();
}

}  // namespace

std::string pointerActionName(PointerAction action) {
  switch (action) {
    case PointerAction::move:
      return "move";
    case PointerAction::down:
      return "down";
    case PointerAction::up:
      return "up";
    case PointerAction::click:
      return "click";
    case PointerAction::scroll:
      return "scroll";
  }
  return "move";
}

std::optional<PointerAction> parsePointerAction(const std::string &name) {
  if (name == "move") return PointerAction::move;
  if (name == "down") return PointerAction::down;
  if (name == "up") return PointerAction::up;
  if (name == "click") return PointerAction::click;
  if (name == "scroll") return PointerAction::scroll;
  return std::nullopt;
}

Header decodeHeader(const Json &value) {
  const Json &object = expectObject(value);
  requiredLiteral(object, "type", "header");
  if (requiredNumber(object, "version") != 1) throw std::runtime_error("unsupported header version");
  requiredLiteral(object, "encoding", "base64");
  return Header{requiredNumber(object, "cols"), requiredNumber(object, "rows")};
}

Output decodeOutput(const Json &value) {
  const Json &object = expectObject(value);
  requiredLiteral(object, "type", "output");
  return Output{requiredNumber(object, "at_ms"), requiredString(object, "data")};
}

Resize decodeResize(const Json &value) {
  const Json &object = expectObject(value);
  requiredLiteral(object, "type", "resize");
  return Resize{requiredNumber(object, "at_ms"), requiredNumber(object, "cols"), requiredNumber(object, "rows")};
}

Event decodeEvent(const Json &value) {
  const Json &object = expectObject(value);
  const std::string type = requiredString(object, "type");
  if (type == "header") return decodeHeader(object);
  if (type == "output") return decodeOutput(object);
  if (type == "resize") return decodeResize(object);
  throw std::runtime_error("unknown event type: " + type);
}

Pointer decodePointer(const Json &value) {
  const Json &object = expectObject(value);
  const auto action = parsePointerAction(requiredString(object, "action"));
  if (!action) throw std::runtime_error("unknown pointer action");
  return Pointer{requiredNumber(object, "atMs"), *action, requiredNumber(object, "x"), requiredNumber(object, "y")};
}

OrderedJson encodeHeader(const Header &header) {
  OrderedJson out = OrderedJson::object();
  out["type"] = "header";
  out["version"] = 1;
  out["cols"] = numberJson(header.cols);
  out["rows"] = numberJson(header.rows);
  out["encoding"] = "base64";
  return out;
}

OrderedJson encodeOutput(const Output &output) {
  OrderedJson out = OrderedJson::object();
  out["type"] = "output";
  out["at_ms"] = numberJson(output.at_ms);
  out["data"] = output.data;
  return out;
}

OrderedJson encodeResize(const Resize &resize) {
  OrderedJson out = OrderedJson::object();
  out["type"] = "resize";
  out["at_ms"] = numberJson(resize.at_ms);
  out["cols"] = numberJson(resize.cols);
  out["rows"] = numberJson(resize.rows);
  return out;
}

OrderedJson encodeEvent(const Event &event) {
  return std::visit(
      [](const auto &item) -> OrderedJson {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, Header>) {
          return encodeHeader(item);
        } else if constexpr (std::is_same_v<T, Output>) {
          return encodeOutput(item);
        } else {
          return encodeResize(item);
        }
      },
      event);
}

OrderedJson encodePointer(const Pointer &pointer) {
  OrderedJson out = OrderedJson::object();
  out["atMs"] = numberJson(pointer.at_ms);
  out["action"] = pointerActionName(pointer.action);
  out["x"] = numberJson(pointer.x);
  out["y"] = numberJson(pointer.y);
  return out;
}

std::string pointerPath(const std::string &path) {
  constexpr std::string_view suffix = ".jsonl";
  if (path.size() >= suffix.size() &&
      path.compare(path.size() - suffix.size(), suffix.size(), suffix) == 0) {
    return path.substr(0, path.size() - suffix.size()) + ".pointers.jsonl";
  }
  return path + ".pointers.jsonl";
}

Result<std::unique_ptr<Timeline>, std::string> Timeline::create(const std::string &path, double cols, double rows,
                                                                 Clock clock) {
  const std::filesystem::path target(path);
  if (target.has_parent_path()) {
    std::error_code ec;
    std::filesystem::create_directories(target.parent_path(), ec);
    if (ec) return Result<std::unique_ptr<Timeline>, std::string>::err("failed to create timeline directory: " + ec.message());
  }
  auto timeline = std::unique_ptr<Timeline>(new Timeline(path, cols, rows, clock ? std::move(clock) : Clock(defaultClock)));
  timeline->output_.open(path, std::ios::binary | std::ios::trunc);
  if (!timeline->output_.is_open()) return Result<std::unique_ptr<Timeline>, std::string>::err("failed to open timeline: " + path);
  if (!writeLine(timeline->output_, encodeHeader(Header{cols, rows}))) {
    timeline->failure_ = "failed to write timeline header";
    return Result<std::unique_ptr<Timeline>, std::string>::err(timeline->failure_);
  }
  return Result<std::unique_ptr<Timeline>, std::string>::ok(std::move(timeline));
}

Timeline::Timeline(std::string path, double cols, double rows, Clock clock)
    : path_(std::move(path)), columns_(cols), rows_(rows), clock_(std::move(clock)) {
  started_ = clock_();
}

Timeline::~Timeline() = default;

double Timeline::elapsed() const {
  const double since = std::round(clock_() - started_);
  return since < 0 ? 0 : since;
}

void Timeline::appendOutput(const std::string &data, double at_ms) {
  if (!failure_.empty()) return;
  const Output event{at_ms, util::bytesToBase64(
      std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(data.data()), data.size()))};
  if (!writeLine(output_, encodeOutput(event))) failure_ = "failed to write output event";
}

void Timeline::write(const std::string &chunk) {
  if (ended_ || !failure_.empty()) return;
  appendOutput(chunk, elapsed());
}

void Timeline::resize(double cols, double rows) {
  if (ended_ || !failure_.empty()) return;
  const Resize event{elapsed(), cols, rows};
  if (!writeLine(output_, encodeResize(event))) failure_ = "failed to write resize event";
}

void Timeline::pointer(PointerAction action, double x, double y) {
  if (ended_ || !failure_.empty()) return;
  if (!pointers_) {
    pointers_.emplace();
    pointers_->open(pointerPath(path_), std::ios::binary | std::ios::trunc);
    if (!pointers_->is_open()) {
      pointers_.reset();
      failure_ = "failed to open pointer sidecar";
      return;
    }
  }
  const Pointer event{elapsed(), action, x, y};
  if (!writeLine(*pointers_, encodePointer(event))) failure_ = "failed to write pointer event";
}

Result<std::string, std::string> Timeline::finish() {
  if (done_) return *done_;
  done_ = finishOnce();
  return *done_;
}

Result<std::string, std::string> Timeline::finishOnce() {
  ended_ = true;
  if (failure_.empty()) appendOutput("", elapsed());
  if (output_.is_open()) output_.close();
  if (pointers_ && pointers_->is_open()) pointers_->close();
  if (!failure_.empty()) return Result<std::string, std::string>::err(failure_);
  return Result<std::string, std::string>::ok(path_);
}

}  // namespace lazycode::simulation::recording
