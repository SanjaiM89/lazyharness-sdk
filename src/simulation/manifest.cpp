#include "simulation/manifest.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>

namespace lazycode::simulation::manifest {
namespace {

namespace fs = std::filesystem;

bool isPositiveInt(const Json &value) {
  if (!value.is_number()) return false;
  const double number = value.get<double>();
  return number >= 1 && static_cast<double>(static_cast<int64_t>(number)) == number;
}

bool isAbsolutePath(const Json &value) {
  return value.is_string() && fs::path(value.get<std::string>()).is_absolute();
}

bool validEndpoint(const std::string &value) {
  if (value.empty()) return false;
  for (unsigned char ch : value) {
    if (ch <= 0x20 || ch == 0x7f) return false;
  }
  const auto schemeEnd = value.find("://");
  if (schemeEnd == std::string::npos) return false;
  std::string scheme = value.substr(0, schemeEnd);
  for (char &ch : scheme) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  if (scheme != "ws") return false;
  std::size_t start = schemeEnd + 3;
  const auto authorityEnd = value.find_first_of("/?#", start);
  std::string authority = value.substr(start, authorityEnd == std::string::npos ? std::string::npos : authorityEnd - start);
  const auto at = authority.rfind('@');
  if (at != std::string::npos) authority = authority.substr(at + 1);
  const auto colon = authority.rfind(':');
  if (colon == std::string::npos) return false;
  const std::string host = authority.substr(0, colon);
  const std::string port = authority.substr(colon + 1);
  if (host != "127.0.0.1" || port.empty()) return false;
  int64_t number = 0;
  for (char ch : port) {
    if (ch < '0' || ch > '9') return false;
    number = number * 10 + (ch - '0');
    if (number > 65535) return false;
  }
  return true;
}

bool decodeViewport(const Json &value, Viewport &out) {
  if (!value.is_object()) return false;
  const auto cols = value.find("cols");
  const auto rows = value.find("rows");
  if (cols == value.end() || rows == value.end() || !isPositiveInt(*cols) || !isPositiveInt(*rows)) return false;
  out.cols = static_cast<int64_t>(cols->get<double>());
  out.rows = static_cast<int64_t>(rows->get<double>());
  return true;
}

bool decodeTimeline(const Json &value, TimelineRecording &out) {
  if (!value.is_object()) return false;
  const auto timeline = value.find("timeline");
  if (timeline == value.end() || !isAbsolutePath(*timeline)) return false;
  out.timeline = timeline->get<std::string>();
  return true;
}

bool decodeVideo(const Json &value, VideoRecording &out) {
  if (!value.is_object()) return false;
  const auto video = value.find("video");
  if (video == value.end() || !isAbsolutePath(*video)) return false;
  out.video = video->get<std::string>();
  if (const auto fps = value.find("fps"); fps != value.end()) {
    if (!isPositiveInt(*fps)) return false;
    out.fps = static_cast<int64_t>(fps->get<double>());
  }
  return true;
}

ResolveError configError(const std::string &message, Json cause) {
  return ResolveError{"config", std::nullopt, "Invalid Drive configuration: " + message, std::move(cause)};
}

std::string joinPath(const std::string &base, const std::string &leaf) {
  return (fs::path(base) / leaf).string();
}

}  // namespace

Result<Manifest, std::string> decode(const Json &value) {
  if (!value.is_object()) return Result<Manifest, std::string>::err("expected an object");
  Manifest out;
  const auto endpoints = value.find("endpoints");
  if (endpoints == value.end() || !endpoints->is_object()) {
    return Result<Manifest, std::string>::err("missing endpoints");
  }
  const auto ui = endpoints->find("ui");
  const auto backend = endpoints->find("backend");
  if (ui == endpoints->end() || !ui->is_string() || !validEndpoint(ui->get<std::string>())) {
    return Result<Manifest, std::string>::err("a loopback WebSocket endpoint with an explicit port");
  }
  if (backend == endpoints->end() || !backend->is_string() || !validEndpoint(backend->get<std::string>())) {
    return Result<Manifest, std::string>::err("a loopback WebSocket endpoint with an explicit port");
  }
  out.endpoints = Manifest::Endpoints{ui->get<std::string>(), backend->get<std::string>()};
  if (const auto viewport = value.find("viewport"); viewport != value.end()) {
    Viewport parsed;
    if (!decodeViewport(*viewport, parsed)) return Result<Manifest, std::string>::err("invalid viewport");
    out.viewport = parsed;
  }
  if (const auto recording = value.find("recording"); recording != value.end()) {
    TimelineRecording timeline;
    VideoRecording video;
    const bool isTimeline = decodeTimeline(*recording, timeline);
    const bool isVideo = decodeVideo(*recording, video);
    if (isTimeline == isVideo) return Result<Manifest, std::string>::err("invalid recording");
    if (isTimeline) {
      out.recording = Recording{timeline};
    } else {
      out.recording = Recording{video};
    }
  }
  return Result<Manifest, std::string>::ok(std::move(out));
}

Result<Manifest, ResolveError> resolve(const ResolveInput &input) {
  if (!input.opencodeDrive) return Result<Manifest, ResolveError>::err(configError("missing OPENCODE_DRIVE", "missing"));
  static const std::regex namePattern("^[a-zA-Z0-9][a-zA-Z0-9._-]{0,63}$");
  if (!std::regex_match(*input.opencodeDrive, namePattern)) {
    return Result<Manifest, ResolveError>::err(
        configError("OPENCODE_DRIVE must be a valid Drive instance name", "invalid"));
  }
  if (*input.opencodeDrive == "1") return Result<Manifest, ResolveError>::ok(defaults);

  const std::string state = input.xdgStateHome ? *input.xdgStateHome
                                               : joinPath(joinPath(input.home, ".local"), "state");
  const std::string directory =
      input.driveRegistryDir ? *input.driveRegistryDir : joinPath(joinPath(state, "opencode-drive"), "instances");
  const std::string file = joinPath(directory, *input.opencodeDrive + ".json");

  if (!input.readFileString) {
    return Result<Manifest, ResolveError>::err(
        ResolveError{"read", file, "Failed to read Drive manifest: " + file, "no filesystem"});
  }
  const ReadResult contents = input.readFileString(file);
  if (!contents.hasValue()) {
    const ReadFailure &failure = contents.error();
    if (failure.notFound) {
      return Result<Manifest, ResolveError>::err(
          ResolveError{"not-found", file, "Drive manifest not found: " + file, failure.message});
    }
    return Result<Manifest, ResolveError>::err(ResolveError{
        "read", file, "Failed to read Drive manifest: " + file + ": " + failure.message, failure.message});
  }
  Json document;
  try {
    document = Json::parse(contents.value());
  } catch (const std::exception &error) {
    return Result<Manifest, ResolveError>::err(
        ResolveError{"decode", file, "Invalid Drive manifest: " + file + ": " + error.what(), error.what()});
  }
  const auto decoded = decode(document);
  if (!decoded.hasValue()) {
    return Result<Manifest, ResolveError>::err(
        ResolveError{"decode", file, "Invalid Drive manifest: " + file + ": " + decoded.error(), decoded.error()});
  }
  return Result<Manifest, ResolveError>::ok(decoded.value());
}

Result<Manifest, ResolveError> resolve() {
  ResolveInput input;
  if (const char *drive = std::getenv("OPENCODE_DRIVE")) input.opencodeDrive = drive;
  if (const char *state = std::getenv("XDG_STATE_HOME")) input.xdgStateHome = state;
  if (const char *registry = std::getenv("DRIVE_REGISTRY_DIR")) input.driveRegistryDir = registry;
  if (const char *home = std::getenv("HOME")) input.home = home;
  input.readFileString = [](const std::string &path) -> ReadResult {
    std::error_code error;
    const bool exists = fs::exists(path, error);
    if (!exists && !error) return ReadResult::err(ReadFailure{true, "NotFound"});
    if (error) return ReadResult::err(ReadFailure{false, error.message()});
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return ReadResult::err(ReadFailure{false, "failed to open file"});
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    if (stream.bad()) return ReadResult::err(ReadFailure{false, "failed to read file"});
    return ReadResult::ok(buffer.str());
  };
  return resolve(input);
}

}  // namespace lazycode::simulation::manifest
