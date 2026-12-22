#include "schema/job.hpp"

namespace lazycode::schema::job {

std::string_view toString(Kind value) {
  switch (value) {
    case Kind::shell: return "shell";
    case Kind::subagent: return "subagent";
    case Kind::image: return "image";
    case Kind::video: return "video";
    case Kind::codemode: return "codemode";
  }
  return "shell";
}

std::string_view toString(Status value) {
  switch (value) {
    case Status::running: return "running";
    case Status::completed: return "completed";
    case Status::error: return "error";
    case Status::cancelled: return "cancelled";
  }
  return "running";
}

std::optional<Status> statusFromString(std::string_view value) {
  if (value == "running") return Status::running;
  if (value == "completed") return Status::completed;
  if (value == "error") return Status::error;
  if (value == "cancelled") return Status::cancelled;
  return std::nullopt;
}

namespace events {

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "experimental.job.updated",
      .schema = {event::field<Info>("info")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Updated()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::job

namespace lazycode::schema {
namespace job_ns = job;

namespace {

job_ns::Base decodeBase(ObjectDecoder &fields) {
  job_ns::Base out;
  out.id = fields.required<std::string>("id");
  out.sessionID = fields.required<std::string>("sessionID");
  if (!session_id::isValid(out.sessionID)) fields.fail("sessionID", "expected a ses session id");
  out.status = fields.required<job_ns::Status>("status");
  out.title = fields.optional<std::string>("title");
  if (!fields.has("time")) fields.fail("time", "missing required property");
  const Json time = fields.value().at("time");
  ObjectDecoder timeFields(time);
  out.time.started = timeFields.required<double>("started");
  out.time.completed = timeFields.optional<double>("completed");
  if (fields.has("progress")) {
    const Json progress = fields.value().at("progress");
    ObjectDecoder progressFields(progress);
    job_ns::Progress parsed;
    parsed.progress = progressFields.optional<double>("progress");
    parsed.total = progressFields.optional<double>("total");
    parsed.message = progressFields.optional<std::string>("message");
    parsed.phase = progressFields.optional<std::string>("phase");
    parsed.etaSeconds = progressFields.optional<double>("etaSeconds");
    parsed.previews = progressFields.optional<std::vector<std::string>>("previews");
    out.progress = std::move(parsed);
  }
  return out;
}

Json encodeBase(const job_ns::Base &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["sessionID"] = value.sessionID;
  out["status"] = job_ns::toString(value.status);
  put(out, "title", value.title);
  Json time = Json::object();
  time["started"] = value.time.started;
  put(time, "completed", value.time.completed);
  out["time"] = std::move(time);
  if (value.progress) {
    const auto &progress = *value.progress;
    Json encoded = Json::object();
    put(encoded, "progress", progress.progress);
    put(encoded, "total", progress.total);
    put(encoded, "message", progress.message);
    put(encoded, "phase", progress.phase);
    put(encoded, "etaSeconds", progress.etaSeconds);
    put(encoded, "previews", progress.previews);
    out["progress"] = std::move(encoded);
  }
  return out;
}

}  // namespace

job_ns::Status Codec<job_ns::Status>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = job_ns::statusFromString(text);
  if (!parsed) detail::mismatch("a job status", value);
  return *parsed;
}

Json Codec<job_ns::Status>::encode(job_ns::Status value) { return std::string(job_ns::toString(value)); }

job_ns::Info Codec<job_ns::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string kind = fields.required<std::string>("kind");
  if (kind == "shell") {
    job_ns::Shell out;
    out.base = decodeBase(fields);
    out.shellID = fields.required<std::string>("shellID");
    out.command = fields.required<std::string>("command");
    out.persistent = fields.optional<bool>("persistent");
    return out;
  }
  if (kind == "subagent") {
    job_ns::Subagent out;
    out.base = decodeBase(fields);
    out.childSessionID = fields.required<std::string>("childSessionID");
    if (!session_id::isValid(out.childSessionID)) fields.fail("childSessionID", "expected a ses session id");
    out.agent = fields.required<std::string>("agent");
    out.description = fields.required<std::string>("description");
    return out;
  }
  if (kind == "image") {
    job_ns::Image out;
    out.base = decodeBase(fields);
    out.path = fields.required<std::string>("path");
    out.model = fields.required<std::string>("model");
    return out;
  }
  if (kind == "video") {
    job_ns::Video out;
    out.base = decodeBase(fields);
    out.path = fields.required<std::string>("path");
    return out;
  }
  if (kind == "codemode") {
    job_ns::CodeMode out;
    out.base = decodeBase(fields);
    return out;
  }
  fields.fail("kind", "unknown job kind");
}

Json Codec<job_ns::Info>::encode(const job_ns::Info &value) {
  return std::visit(
      [](const auto &item) {
        using T = std::decay_t<decltype(item)>;
        Json out = encodeBase(item.base);
        if constexpr (std::is_same_v<T, job_ns::Shell>) {
          out["kind"] = "shell";
          out["shellID"] = item.shellID;
          out["command"] = item.command;
          if (item.persistent) out["persistent"] = *item.persistent;
        } else if constexpr (std::is_same_v<T, job_ns::Subagent>) {
          out["kind"] = "subagent";
          out["childSessionID"] = item.childSessionID;
          out["agent"] = item.agent;
          out["description"] = item.description;
        } else if constexpr (std::is_same_v<T, job_ns::Image>) {
          out["kind"] = "image";
          out["path"] = item.path;
          out["model"] = item.model;
        } else if constexpr (std::is_same_v<T, job_ns::Video>) {
          out["kind"] = "video";
          out["path"] = item.path;
        } else {
          out["kind"] = "codemode";
        }
        return out;
      },
      value);
}

}  // namespace lazycode::schema
