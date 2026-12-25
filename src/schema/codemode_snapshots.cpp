#include "schema/codemode_snapshots.hpp"

#include <cmath>
#include <map>
#include <memory>
#include <sstream>

namespace lazycode::schema::codemode_snapshots {

namespace {

std::string numberText(double value) {
  if (std::isfinite(value) && value == std::floor(value) && std::abs(value) < 1e21) {
    return std::to_string(static_cast<int64_t>(value));
  }
  std::ostringstream out;
  out << value;
  return out.str();
}

}  // namespace

std::string TooLargeError::message() const {
  return "Code mode snapshot is " + numberText(size) + " bytes, over the " + numberText(max) + " byte limit";
}

std::string WriteError::message() const {
  return "Could not save Code Mode snapshot " + Json(runID).dump();
}

Interface memory() {
  auto saved = std::make_shared<std::map<std::string, Saved>>();
  Interface out;
  out.write = [saved](const std::string &runID, const Header &header,
                      const std::vector<uint8_t> &bytes) -> WriteResult {
    (*saved)[runID] = Saved{header, bytes};
    return WriteResult::ok();
  };
  out.read = [saved](const std::string &runID) -> std::optional<Saved> {
    const auto found = saved->find(runID);
    if (found == saved->end()) return std::nullopt;
    return found->second;
  };
  out.remove = [saved](const std::string &runID) { saved->erase(runID); };
  out.sweep = [saved](const SweepOptions &options) {
    if (saved->empty()) return;
    const std::set<std::string> keep = options.keep ? options.keep() : std::set<std::string>{};
    for (auto entry = saved->begin(); entry != saved->end();) {
      if (keep.count(entry->first) == 0) {
        entry = saved->erase(entry);
      } else {
        ++entry;
      }
    }
  };
  return out;
}

}  // namespace lazycode::schema::codemode_snapshots

namespace lazycode::schema {
namespace cs = codemode_snapshots;

namespace {

void requireTag(ObjectDecoder &fields, std::string_view expected) {
  if (fields.required<std::string>("_tag") != expected) {
    fields.fail("_tag", "expected " + std::string(expected));
  }
}

}  // namespace

cs::Header Codec<cs::Header>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cs::Header out;
  out.fingerprint = fields.required<std::string>("fingerprint");
  out.runID = fields.required<std::string>("runID");
  out.sessionID = fields.required<std::string>("sessionID");
  out.state = fields.required<Json>("state");
  out.repl = fields.optional<bool>("repl");
  return out;
}

Json Codec<cs::Header>::encode(const cs::Header &value) {
  Json out = Json::object();
  out["fingerprint"] = value.fingerprint;
  out["runID"] = value.runID;
  out["sessionID"] = value.sessionID;
  out["state"] = value.state;
  put(out, "repl", value.repl);
  return out;
}

cs::Defect Codec<cs::Defect>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cs::Defect out;
  out.name = fields.required<std::string>("name");
  out.message = fields.required<std::string>("message");
  out.stack = fields.optional<std::string>("stack");
  return out;
}

Json Codec<cs::Defect>::encode(const cs::Defect &value) {
  Json out = Json::object();
  out["name"] = value.name;
  out["message"] = value.message;
  put(out, "stack", value.stack);
  return out;
}

cs::TooLargeError Codec<cs::TooLargeError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, cs::TooLargeError::type);
  cs::TooLargeError out;
  out.size = fields.required<double>("size");
  out.max = fields.required<double>("max");
  return out;
}

Json Codec<cs::TooLargeError>::encode(const cs::TooLargeError &value) {
  Json out = Json::object();
  out["_tag"] = cs::TooLargeError::type;
  out["size"] = value.size;
  out["max"] = value.max;
  return out;
}

cs::WriteError Codec<cs::WriteError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, cs::WriteError::type);
  cs::WriteError out;
  out.runID = fields.required<std::string>("runID");
  out.cause = fields.required<cs::Defect>("cause");
  return out;
}

Json Codec<cs::WriteError>::encode(const cs::WriteError &value) {
  Json out = Json::object();
  out["_tag"] = cs::WriteError::type;
  out["runID"] = value.runID;
  put(out, "cause", value.cause);
  return out;
}

}  // namespace lazycode::schema
