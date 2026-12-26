#pragma once

#include <cstdint>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>

#include "schema/codec.hpp"
#include "util/result.hpp"

namespace lazycode::simulation::recording {

using Json = lazycode::schema::Json;
using OrderedJson = nlohmann::ordered_json;

struct Header {
  double cols = 0;
  double rows = 0;

  bool operator==(const Header &) const = default;
};

struct Output {
  double at_ms = 0;
  std::string data;

  bool operator==(const Output &) const = default;
};

struct Resize {
  double at_ms = 0;
  double cols = 0;
  double rows = 0;

  bool operator==(const Resize &) const = default;
};

using Event = std::variant<Header, Output, Resize>;

enum class PointerAction { move, down, up, click, scroll };

std::string pointerActionName(PointerAction action);
std::optional<PointerAction> parsePointerAction(const std::string &name);

struct Pointer {
  double at_ms = 0;
  PointerAction action = PointerAction::move;
  double x = 0;
  double y = 0;

  bool operator==(const Pointer &) const = default;
};

Header decodeHeader(const Json &value);
Output decodeOutput(const Json &value);
Resize decodeResize(const Json &value);
Event decodeEvent(const Json &value);
Pointer decodePointer(const Json &value);

OrderedJson encodeHeader(const Header &header);
OrderedJson encodeOutput(const Output &output);
OrderedJson encodeResize(const Resize &resize);
OrderedJson encodeEvent(const Event &event);
OrderedJson encodePointer(const Pointer &pointer);

// Returns the sidecar path: a trailing ".jsonl" is replaced by
// ".pointers.jsonl" (or appended when the path has no suffix).
std::string pointerPath(const std::string &path);

// Writes a versioned JSONL terminal timeline and an optional pointer sidecar
// sharing one monotonic millisecond clock. Clock values are milliseconds from
// an arbitrary origin; the default uses a steady clock.
class Timeline {
 public:
  using Clock = std::function<double()>;

  // Creates parent directories, truncates the output file and writes the
  // header line.
  static Result<std::unique_ptr<Timeline>, std::string> create(const std::string &path, double cols,
                                                               double rows, Clock clock = {});

  Timeline(const Timeline &) = delete;
  Timeline &operator=(const Timeline &) = delete;
  ~Timeline();

  bool isTTY() const { return true; }
  double colorDepth() const { return 24; }
  const std::string &path() const { return path_; }
  double columns() const { return columns_; }
  double rows() const { return rows_; }

  // Records one chunk of terminal output at the current clock time. Writes
  // after finish are ignored.
  void write(const std::string &chunk);
  void resize(double cols, double rows);
  void pointer(PointerAction action, double x, double y);

  // Emits the final empty output event, closes both streams and returns the
  // timeline path or the first stream failure. Repeated calls return the
  // same result without writing again.
  Result<std::string, std::string> finish();

 private:
  Timeline(std::string path, double cols, double rows, Clock clock);

  double elapsed() const;
  void appendOutput(const std::string &data, double at_ms);
  Result<std::string, std::string> finishOnce();

  std::string path_;
  double columns_ = 0;
  double rows_ = 0;
  Clock clock_;
  double started_ = 0;
  std::ofstream output_;
  std::optional<std::ofstream> pointers_;
  std::string failure_;
  bool ended_ = false;
  std::optional<Result<std::string, std::string>> done_;
};

}  // namespace lazycode::simulation::recording
