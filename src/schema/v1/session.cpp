#include "schema/v1/session.hpp"

#include "schema/identifier.hpp"
#include "schema/session_id.hpp"
#include "schema/workspace_id.hpp"

namespace lazycode::schema::session_v1 {

bool isValidMessageID(std::string_view value) { return value.starts_with("msg"); }

MessageID ascendingMessageID(std::optional<MessageID> id) { return id ? *id : "msg_" + identifier::ascending(); }

bool isValidPartID(std::string_view value) { return value.starts_with("prt"); }

PartID ascendingPartID(std::optional<PartID> id) { return id ? *id : "prt_" + identifier::ascending(); }

const event::Definition &Created() {
  static const event::Definition definition = event::durable(event::Input{
      .type = "session.created",
      .durable = event::DurableInfo{.version = 1, .aggregate = "sessionID"},
      .schema = {event::field<std::string>("sessionID"), event::field<SessionInfo>("info")},
  });
  return definition;
}

const event::Definition &Updated() {
  static const event::Definition definition = event::durable(event::Input{
      .type = "session.updated",
      .durable = event::DurableInfo{.version = 1, .aggregate = "sessionID"},
      .schema = {event::field<std::string>("sessionID"), event::field<SessionInfo>("info")},
  });
  return definition;
}

const event::Definition &Deleted() {
  static const event::Definition definition = event::durable(event::Input{
      .type = "session.deleted",
      .durable = event::DurableInfo{.version = 1, .aggregate = "sessionID"},
      .schema = {event::field<std::string>("sessionID"), event::field<SessionInfo>("info")},
  });
  return definition;
}

const event::Definition &MessageUpdated() {
  static const event::Definition definition = event::durable(event::Input{
      .type = "message.updated",
      .durable = event::DurableInfo{.version = 1, .aggregate = "sessionID"},
      .schema = {event::field<std::string>("sessionID"), event::field<Info>("info")},
  });
  return definition;
}

const event::Definition &MessageRemoved() {
  static const event::Definition definition = event::durable(event::Input{
      .type = "message.removed",
      .durable = event::DurableInfo{.version = 1, .aggregate = "sessionID"},
      .schema = {event::field<std::string>("sessionID"), event::field<std::string>("messageID")},
  });
  return definition;
}

const event::Definition &PartUpdated() {
  static const event::Definition definition = event::durable(event::Input{
      .type = "message.part.updated",
      .durable = event::DurableInfo{.version = 1, .aggregate = "sessionID"},
      .schema = {event::field<std::string>("sessionID"), event::field<Part>("part"), event::field<double>("time")},
  });
  return definition;
}

const event::Definition &PartRemoved() {
  static const event::Definition definition = event::durable(event::Input{
      .type = "message.part.removed",
      .durable = event::DurableInfo{.version = 1, .aggregate = "sessionID"},
      .schema = {event::field<std::string>("sessionID"), event::field<std::string>("messageID"),
                 event::field<std::string>("partID")},
  });
  return definition;
}

const event::Definition &PartDelta() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "message.part.delta",
      .schema = {event::field<std::string>("sessionID"), event::field<std::string>("messageID"),
                 event::field<std::string>("partID"), event::field<std::string>("field"),
                 event::field<std::string>("delta")},
  });
  return definition;
}

const event::Definition &Diff() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "session.diff",
      .schema = {event::field<std::string>("sessionID"),
                 event::field<std::vector<file_diff::LegacyInfo>>("diff")},
  });
  return definition;
}

const event::Definition &Error() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "session.error",
      .schema = {event::optionalField<std::string>("sessionID"), event::optionalField<AssistantError>("error")},
  });
  return definition;
}

namespace events {

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory(
      {Created(), Updated(), Deleted(), MessageUpdated(), MessageRemoved(), PartUpdated(), PartRemoved(), PartDelta(),
       Diff(), Error()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::session_v1

namespace lazycode::schema {
namespace sv1 = session_v1;

namespace {

int64_t requiredCount(ObjectDecoder &fields, const char *key) {
  const int64_t value = fields.required<int64_t>(key);
  if (value < 0) fields.fail(key, "expected a non-negative integer");
  return value;
}

std::optional<int64_t> optionalCount(ObjectDecoder &fields, const char *key) {
  const auto value = fields.optional<int64_t>(key);
  if (value && *value < 0) fields.fail(key, "expected a non-negative integer");
  return value;
}

void requireSessionID(ObjectDecoder &fields, const char *key, const std::string &value) {
  if (!session_id::isValid(value)) fields.fail(key, "expected a ses session id");
}

sv1::PartBase decodePartBase(ObjectDecoder &fields) {
  sv1::PartBase out;
  out.id = fields.required<std::string>("id");
  if (!sv1::isValidPartID(out.id)) fields.fail("id", "expected a prt part id");
  out.sessionID = fields.required<std::string>("sessionID");
  requireSessionID(fields, "sessionID", out.sessionID);
  out.messageID = fields.required<std::string>("messageID");
  if (!sv1::isValidMessageID(out.messageID)) fields.fail("messageID", "expected a msg message id");
  return out;
}

void encodePartBase(Json &out, const sv1::PartBase &base) {
  out["id"] = base.id;
  out["sessionID"] = base.sessionID;
  out["messageID"] = base.messageID;
}

sv1::MessageBase decodeMessageBase(ObjectDecoder &fields) {
  sv1::MessageBase out;
  out.id = fields.required<std::string>("id");
  if (!sv1::isValidMessageID(out.id)) fields.fail("id", "expected a msg message id");
  out.sessionID = fields.required<std::string>("sessionID");
  requireSessionID(fields, "sessionID", out.sessionID);
  return out;
}

void encodeMessageBase(Json &out, const sv1::MessageBase &base) {
  out["id"] = base.id;
  out["sessionID"] = base.sessionID;
}

// Named errors wrap their fields in a `data` object under a literal `name`.
ObjectDecoder errorData(const Json &value, const char *expectedName) {
  ObjectDecoder fields(value);
  const std::string name = fields.required<std::string>("name");
  if (name != expectedName) fields.fail("name", std::string("expected \"") + expectedName + "\"");
  if (!fields.has("data")) fields.fail("data", "missing required property");
  return ObjectDecoder(fields.value().at("data"), "data");
}

Json encodeNamedError(const char *name, const Json &data) { return Json{{"name", name}, {"data", data}}; }

sv1::FileSourceText decodeSourceText(ObjectDecoder &fields) {
  sv1::FileSourceText out;
  out.value = fields.required<std::string>("value");
  out.start = fields.required<double>("start");
  out.end = fields.required<double>("end");
  return out;
}

Json encodeSourceText(const sv1::FileSourceText &value) {
  return Json{{"value", value.value}, {"start", value.start}, {"end", value.end}};
}

sv1::RangePoint decodeRangePoint(ObjectDecoder &fields) {
  sv1::RangePoint out;
  out.line = requiredCount(fields, "line");
  out.character = requiredCount(fields, "character");
  return out;
}

Json encodeRangePoint(const sv1::RangePoint &value) {
  return Json{{"line", value.line}, {"character", value.character}};
}

sv1::Range decodeRange(ObjectDecoder &fields) {
  sv1::Range out;
  if (!fields.has("start")) fields.fail("start", "missing required property");
  if (!fields.has("end")) fields.fail("end", "missing required property");
  ObjectDecoder startFields(fields.value().at("start"), "start");
  ObjectDecoder endFields(fields.value().at("end"), "end");
  out.start = decodeRangePoint(startFields);
  out.end = decodeRangePoint(endFields);
  return out;
}

Json encodeRange(const sv1::Range &value) {
  return Json{{"start", encodeRangePoint(value.start)}, {"end", encodeRangePoint(value.end)}};
}

sv1::FilePart decodeFilePart(const Json &value);
Json encodeFilePart(const sv1::FilePart &value);

sv1::ToolState decodeToolState(const Json &value) {
  ObjectDecoder fields(value);
  const std::string status = fields.required<std::string>("status");
  if (status == "pending") {
    sv1::ToolStatePending out;
    out.input = fields.required<std::map<std::string, Json>>("input");
    out.raw = fields.required<std::string>("raw");
    return out;
  }
  if (status == "running") {
    sv1::ToolStateRunning out;
    out.input = fields.required<std::map<std::string, Json>>("input");
    out.title = fields.optional<std::string>("title");
    out.metadata = fields.optional<std::map<std::string, Json>>("metadata");
    if (!fields.has("time")) fields.fail("time", "missing required property");
    ObjectDecoder timeFields(fields.value().at("time"), "time");
    out.time.start = requiredCount(timeFields, "start");
    return out;
  }
  if (status == "completed") {
    sv1::ToolStateCompleted out;
    out.input = fields.required<std::map<std::string, Json>>("input");
    out.output = fields.required<std::string>("output");
    out.title = fields.required<std::string>("title");
    out.metadata = fields.required<std::map<std::string, Json>>("metadata");
    if (!fields.has("time")) fields.fail("time", "missing required property");
    ObjectDecoder timeFields(fields.value().at("time"), "time");
    out.time.start = requiredCount(timeFields, "start");
    out.time.end = requiredCount(timeFields, "end");
    out.time.compacted = optionalCount(timeFields, "compacted");
    if (fields.has("attachments")) {
      const Json &raw = fields.value().at("attachments");
      if (!raw.is_array()) fields.fail("attachments", "expected array");
      std::vector<sv1::FilePart> attachments;
      for (const Json &item : raw) attachments.push_back(decodeFilePart(item));
      out.attachments = std::move(attachments);
    }
    return out;
  }
  if (status == "error") {
    sv1::ToolStateError out;
    out.input = fields.required<std::map<std::string, Json>>("input");
    out.error = fields.required<std::string>("error");
    out.metadata = fields.optional<std::map<std::string, Json>>("metadata");
    if (!fields.has("time")) fields.fail("time", "missing required property");
    ObjectDecoder timeFields(fields.value().at("time"), "time");
    out.time.start = requiredCount(timeFields, "start");
    out.time.end = requiredCount(timeFields, "end");
    return out;
  }
  fields.fail("status", "unknown tool state");
}

Json encodeToolState(const sv1::ToolState &value) {
  return std::visit(
      [](const auto &state) {
        using T = std::decay_t<decltype(state)>;
        Json out = Json::object();
        if constexpr (std::is_same_v<T, sv1::ToolStatePending>) {
          out["status"] = "pending";
          out["input"] = encodeValue(state.input);
          out["raw"] = state.raw;
        } else if constexpr (std::is_same_v<T, sv1::ToolStateRunning>) {
          out["status"] = "running";
          out["input"] = encodeValue(state.input);
          put(out, "title", state.title);
          put(out, "metadata", state.metadata);
          out["time"] = Json{{"start", state.time.start}};
        } else if constexpr (std::is_same_v<T, sv1::ToolStateCompleted>) {
          out["status"] = "completed";
          out["input"] = encodeValue(state.input);
          out["output"] = state.output;
          out["title"] = state.title;
          out["metadata"] = encodeValue(state.metadata);
          Json time = Json{{"start", state.time.start}, {"end", state.time.end}};
          put(time, "compacted", state.time.compacted);
          out["time"] = std::move(time);
          if (state.attachments) {
            Json attachments = Json::array();
            for (const auto &part : *state.attachments) attachments.push_back(encodeFilePart(part));
            out["attachments"] = std::move(attachments);
          }
        } else {
          out["status"] = "error";
          out["input"] = encodeValue(state.input);
          out["error"] = state.error;
          put(out, "metadata", state.metadata);
          out["time"] = Json{{"start", state.time.start}, {"end", state.time.end}};
        }
        return out;
      },
      value);
}

sv1::FilePart decodeFilePart(const Json &value) {
  ObjectDecoder fields(value);
  sv1::FilePart out;
  out.base = decodePartBase(fields);
  out.mime = fields.required<std::string>("mime");
  out.filename = fields.optional<std::string>("filename");
  out.url = fields.required<std::string>("url");
  out.source = fields.optional<sv1::FilePartSource>("source");
  return out;
}

Json encodeFilePart(const sv1::FilePart &value) {
  Json out = Json::object();
  encodePartBase(out, value.base);
  out["type"] = "file";
  out["mime"] = value.mime;
  put(out, "filename", value.filename);
  out["url"] = value.url;
  put(out, "source", value.source);
  return out;
}

sv1::Part decodePart(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "snapshot") {
    sv1::SnapshotPart out;
    out.base = decodePartBase(fields);
    out.snapshot = fields.required<std::string>("snapshot");
    return out;
  }
  if (type == "patch") {
    sv1::PatchPart out;
    out.base = decodePartBase(fields);
    out.hash = fields.required<std::string>("hash");
    out.files = fields.required<std::vector<std::string>>("files");
    return out;
  }
  if (type == "text") {
    sv1::TextPart out;
    out.base = decodePartBase(fields);
    out.text = fields.required<std::string>("text");
    out.synthetic = fields.optional<bool>("synthetic");
    out.ignored = fields.optional<bool>("ignored");
    out.time = fields.optional<sv1::PartTime>("time");
    out.metadata = fields.optional<std::map<std::string, Json>>("metadata");
    return out;
  }
  if (type == "reasoning") {
    sv1::ReasoningPart out;
    out.base = decodePartBase(fields);
    out.text = fields.required<std::string>("text");
    out.metadata = fields.optional<std::map<std::string, Json>>("metadata");
    out.time = fields.required<sv1::PartTime>("time");
    return out;
  }
  if (type == "file") return decodeFilePart(value);
  if (type == "agent") {
    sv1::AgentPart out;
    out.base = decodePartBase(fields);
    out.name = fields.required<std::string>("name");
    out.source = fields.optional<sv1::SourceRef>("source");
    return out;
  }
  if (type == "compaction") {
    sv1::CompactionPart out;
    out.base = decodePartBase(fields);
    out.auto_ = fields.required<bool>("auto");
    out.overflow = fields.optional<bool>("overflow");
    out.tail_start_id = fields.optional<std::string>("tail_start_id");
    if (out.tail_start_id && !sv1::isValidMessageID(*out.tail_start_id))
      fields.fail("tail_start_id", "expected a msg message id");
    return out;
  }
  if (type == "subtask") {
    sv1::SubtaskPart out;
    out.base = decodePartBase(fields);
    out.prompt = fields.required<std::string>("prompt");
    out.description = fields.required<std::string>("description");
    out.agent = fields.required<std::string>("agent");
    out.model = fields.optional<sv1::SubtaskModel>("model");
    out.command = fields.optional<std::string>("command");
    return out;
  }
  if (type == "retry") {
    sv1::RetryPart out;
    out.base = decodePartBase(fields);
    out.attempt = requiredCount(fields, "attempt");
    out.error = fields.required<sv1::APIError>("error");
    if (!fields.has("time")) fields.fail("time", "missing required property");
    ObjectDecoder timeFields(fields.value().at("time"), "time");
    out.time.created = requiredCount(timeFields, "created");
    return out;
  }
  if (type == "step-start") {
    sv1::StepStartPart out;
    out.base = decodePartBase(fields);
    out.snapshot = fields.optional<std::string>("snapshot");
    return out;
  }
  if (type == "step-finish") {
    sv1::StepFinishPart out;
    out.base = decodePartBase(fields);
    out.reason = fields.required<std::string>("reason");
    out.snapshot = fields.optional<std::string>("snapshot");
    out.cost = fields.required<double>("cost");
    out.tokens = fields.required<sv1::Tokens>("tokens");
    return out;
  }
  if (type == "tool") {
    sv1::ToolPart out;
    out.base = decodePartBase(fields);
    out.callID = fields.required<std::string>("callID");
    out.tool = fields.required<std::string>("tool");
    if (!fields.has("state")) fields.fail("state", "missing required property");
    out.state = decodeToolState(fields.value().at("state"));
    out.metadata = fields.optional<std::map<std::string, Json>>("metadata");
    return out;
  }
  fields.fail("type", "unknown part type");
}

Json encodePart(const sv1::Part &value) {
  return std::visit(
      [](const auto &part) {
        using T = std::decay_t<decltype(part)>;
        Json out = Json::object();
        encodePartBase(out, part.base);
        if constexpr (std::is_same_v<T, sv1::SnapshotPart>) {
          out["type"] = "snapshot";
          out["snapshot"] = part.snapshot;
        } else if constexpr (std::is_same_v<T, sv1::PatchPart>) {
          out["type"] = "patch";
          out["hash"] = part.hash;
          out["files"] = encodeValue(part.files);
        } else if constexpr (std::is_same_v<T, sv1::TextPart>) {
          out["type"] = "text";
          out["text"] = part.text;
          put(out, "synthetic", part.synthetic);
          put(out, "ignored", part.ignored);
          put(out, "time", part.time);
          put(out, "metadata", part.metadata);
        } else if constexpr (std::is_same_v<T, sv1::ReasoningPart>) {
          out["type"] = "reasoning";
          out["text"] = part.text;
          put(out, "metadata", part.metadata);
          out["time"] = encodeValue(part.time);
        } else if constexpr (std::is_same_v<T, sv1::FilePart>) {
          return encodeFilePart(part);
        } else if constexpr (std::is_same_v<T, sv1::AgentPart>) {
          out["type"] = "agent";
          out["name"] = part.name;
          put(out, "source", part.source);
        } else if constexpr (std::is_same_v<T, sv1::CompactionPart>) {
          out["type"] = "compaction";
          out["auto"] = part.auto_;
          put(out, "overflow", part.overflow);
          put(out, "tail_start_id", part.tail_start_id);
        } else if constexpr (std::is_same_v<T, sv1::SubtaskPart>) {
          out["type"] = "subtask";
          out["prompt"] = part.prompt;
          out["description"] = part.description;
          out["agent"] = part.agent;
          put(out, "model", part.model);
          put(out, "command", part.command);
        } else if constexpr (std::is_same_v<T, sv1::RetryPart>) {
          out["type"] = "retry";
          out["attempt"] = part.attempt;
          out["error"] = encodeValue(part.error);
          out["time"] = Json{{"created", part.time.created}};
        } else if constexpr (std::is_same_v<T, sv1::StepStartPart>) {
          out["type"] = "step-start";
          put(out, "snapshot", part.snapshot);
        } else if constexpr (std::is_same_v<T, sv1::StepFinishPart>) {
          out["type"] = "step-finish";
          out["reason"] = part.reason;
          put(out, "snapshot", part.snapshot);
          out["cost"] = part.cost;
          out["tokens"] = encodeValue(part.tokens);
        } else {
          out["type"] = "tool";
          out["callID"] = part.callID;
          out["tool"] = part.tool;
          out["state"] = encodeToolState(part.state);
          put(out, "metadata", part.metadata);
        }
        return out;
      },
      value);
}

sv1::User decodeUser(ObjectDecoder &fields) {
  sv1::User out;
  out.base = decodeMessageBase(fields);
  if (!fields.has("time")) fields.fail("time", "missing required property");
  ObjectDecoder timeFields(fields.value().at("time"), "time");
  out.time.created = timeFields.required<double>("created");
  if (out.time.created < 0) timeFields.fail("created", "expected a non-negative number");
  out.format = fields.optional<sv1::OutputFormat>("format");
  if (fields.has("summary")) {
    ObjectDecoder summaryFields(fields.value().at("summary"), "summary");
    sv1::UserSummary summary;
    summary.title = summaryFields.optional<std::string>("title");
    summary.body = summaryFields.optional<std::string>("body");
    summary.diffs = summaryFields.required<std::vector<file_diff::LegacyInfo>>("diffs");
    out.summary = std::move(summary);
  }
  out.agent = fields.required<std::string>("agent");
  if (!fields.has("model")) fields.fail("model", "missing required property");
  ObjectDecoder modelFields(fields.value().at("model"), "model");
  out.model.providerID = modelFields.required<std::string>("providerID");
  out.model.modelID = modelFields.required<std::string>("modelID");
  out.model.variant = modelFields.optional<std::string>("variant");
  out.system = fields.optional<std::string>("system");
  out.tools = fields.optional<std::map<std::string, bool>>("tools");
  return out;
}

Json encodeUser(const sv1::User &value) {
  Json out = Json::object();
  encodeMessageBase(out, value.base);
  out["role"] = "user";
  out["time"] = Json{{"created", value.time.created}};
  put(out, "format", value.format);
  if (value.summary) {
    Json summary = Json::object();
    put(summary, "title", value.summary->title);
    put(summary, "body", value.summary->body);
    summary["diffs"] = encodeValue(value.summary->diffs);
    out["summary"] = std::move(summary);
  }
  out["agent"] = value.agent;
  Json model = Json::object();
  model["providerID"] = value.model.providerID;
  model["modelID"] = value.model.modelID;
  put(model, "variant", value.model.variant);
  out["model"] = std::move(model);
  put(out, "system", value.system);
  put(out, "tools", value.tools);
  return out;
}

sv1::Assistant decodeAssistant(ObjectDecoder &fields) {
  sv1::Assistant out;
  out.base = decodeMessageBase(fields);
  if (!fields.has("time")) fields.fail("time", "missing required property");
  ObjectDecoder timeFields(fields.value().at("time"), "time");
  out.time.created = requiredCount(timeFields, "created");
  out.time.completed = optionalCount(timeFields, "completed");
  out.error = fields.optional<sv1::AssistantError>("error");
  out.parentID = fields.required<std::string>("parentID");
  if (!sv1::isValidMessageID(out.parentID)) fields.fail("parentID", "expected a msg message id");
  out.modelID = fields.required<std::string>("modelID");
  out.providerID = fields.required<std::string>("providerID");
  out.mode = fields.required<std::string>("mode");
  out.agent = fields.required<std::string>("agent");
  if (!fields.has("path")) fields.fail("path", "missing required property");
  ObjectDecoder pathFields(fields.value().at("path"), "path");
  out.path.cwd = pathFields.required<std::string>("cwd");
  out.path.root = pathFields.required<std::string>("root");
  out.summary = fields.optional<bool>("summary");
  out.cost = fields.required<double>("cost");
  out.tokens = fields.required<sv1::Tokens>("tokens");
  if (fields.has("structured")) out.structured = fields.value().at("structured");
  out.variant = fields.optional<std::string>("variant");
  out.finish = fields.optional<std::string>("finish");
  return out;
}

Json encodeAssistant(const sv1::Assistant &value) {
  Json out = Json::object();
  encodeMessageBase(out, value.base);
  out["role"] = "assistant";
  Json time = Json::object();
  time["created"] = value.time.created;
  put(time, "completed", value.time.completed);
  out["time"] = std::move(time);
  put(out, "error", value.error);
  out["parentID"] = value.parentID;
  out["modelID"] = value.modelID;
  out["providerID"] = value.providerID;
  out["mode"] = value.mode;
  out["agent"] = value.agent;
  out["path"] = Json{{"cwd", value.path.cwd}, {"root", value.path.root}};
  put(out, "summary", value.summary);
  out["cost"] = value.cost;
  out["tokens"] = encodeValue(value.tokens);
  if (value.structured) out["structured"] = *value.structured;
  put(out, "variant", value.variant);
  put(out, "finish", value.finish);
  return out;
}

}  // namespace

sv1::OutputLengthError Codec<sv1::OutputLengthError>::decode(const Json &value) {
  (void)errorData(value, "MessageOutputLengthError");
  return {};
}

Json Codec<sv1::OutputLengthError>::encode(const sv1::OutputLengthError &) {
  return encodeNamedError("MessageOutputLengthError", Json::object());
}

sv1::AuthError Codec<sv1::AuthError>::decode(const Json &value) {
  ObjectDecoder data = errorData(value, "ProviderAuthError");
  sv1::AuthError out;
  out.providerID = data.required<std::string>("providerID");
  out.message = data.required<std::string>("message");
  return out;
}

Json Codec<sv1::AuthError>::encode(const sv1::AuthError &value) {
  return encodeNamedError("ProviderAuthError", Json{{"providerID", value.providerID}, {"message", value.message}});
}

sv1::AbortedError Codec<sv1::AbortedError>::decode(const Json &value) {
  ObjectDecoder data = errorData(value, "MessageAbortedError");
  return {data.required<std::string>("message")};
}

Json Codec<sv1::AbortedError>::encode(const sv1::AbortedError &value) {
  return encodeNamedError("MessageAbortedError", Json{{"message", value.message}});
}

sv1::StructuredOutputError Codec<sv1::StructuredOutputError>::decode(const Json &value) {
  ObjectDecoder data = errorData(value, "StructuredOutputError");
  sv1::StructuredOutputError out;
  out.message = data.required<std::string>("message");
  out.retries = requiredCount(data, "retries");
  return out;
}

Json Codec<sv1::StructuredOutputError>::encode(const sv1::StructuredOutputError &value) {
  return encodeNamedError("StructuredOutputError", Json{{"message", value.message}, {"retries", value.retries}});
}

sv1::APIError Codec<sv1::APIError>::decode(const Json &value) {
  ObjectDecoder data = errorData(value, "APIError");
  sv1::APIError out;
  out.message = data.required<std::string>("message");
  out.statusCode = optionalCount(data, "statusCode");
  out.isRetryable = data.required<bool>("isRetryable");
  out.responseHeaders = data.optional<std::map<std::string, std::string>>("responseHeaders");
  out.responseBody = data.optional<std::string>("responseBody");
  out.metadata = data.optional<std::map<std::string, std::string>>("metadata");
  return out;
}

Json Codec<sv1::APIError>::encode(const sv1::APIError &value) {
  Json data = Json::object();
  data["message"] = value.message;
  put(data, "statusCode", value.statusCode);
  data["isRetryable"] = value.isRetryable;
  put(data, "responseHeaders", value.responseHeaders);
  put(data, "responseBody", value.responseBody);
  put(data, "metadata", value.metadata);
  return encodeNamedError("APIError", std::move(data));
}

sv1::ContextOverflowError Codec<sv1::ContextOverflowError>::decode(const Json &value) {
  ObjectDecoder data = errorData(value, "ContextOverflowError");
  sv1::ContextOverflowError out;
  out.message = data.required<std::string>("message");
  out.responseBody = data.optional<std::string>("responseBody");
  return out;
}

Json Codec<sv1::ContextOverflowError>::encode(const sv1::ContextOverflowError &value) {
  Json data = Json::object();
  data["message"] = value.message;
  put(data, "responseBody", value.responseBody);
  return encodeNamedError("ContextOverflowError", std::move(data));
}

sv1::ContentFilterError Codec<sv1::ContentFilterError>::decode(const Json &value) {
  ObjectDecoder data = errorData(value, "ContentFilterError");
  return {data.required<std::string>("message")};
}

Json Codec<sv1::ContentFilterError>::encode(const sv1::ContentFilterError &value) {
  return encodeNamedError("ContentFilterError", Json{{"message", value.message}});
}

sv1::UnknownError Codec<sv1::UnknownError>::decode(const Json &value) {
  ObjectDecoder data = errorData(value, "UnknownError");
  sv1::UnknownError out;
  out.message = data.required<std::string>("message");
  out.ref = data.optional<std::string>("ref");
  return out;
}

Json Codec<sv1::UnknownError>::encode(const sv1::UnknownError &value) {
  Json data = Json::object();
  data["message"] = value.message;
  put(data, "ref", value.ref);
  return encodeNamedError("UnknownError", std::move(data));
}

sv1::AssistantError Codec<sv1::AssistantError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string name = fields.required<std::string>("name");
  if (name == "ProviderAuthError") return decodeValue<sv1::AuthError>(value);
  if (name == "UnknownError") return decodeValue<sv1::UnknownError>(value);
  if (name == "MessageOutputLengthError") return decodeValue<sv1::OutputLengthError>(value);
  if (name == "MessageAbortedError") return decodeValue<sv1::AbortedError>(value);
  if (name == "StructuredOutputError") return decodeValue<sv1::StructuredOutputError>(value);
  if (name == "ContextOverflowError") return decodeValue<sv1::ContextOverflowError>(value);
  if (name == "ContentFilterError") return decodeValue<sv1::ContentFilterError>(value);
  if (name == "APIError") return decodeValue<sv1::APIError>(value);
  fields.fail("name", "unknown assistant error");
}

Json Codec<sv1::AssistantError>::encode(const sv1::AssistantError &value) {
  return std::visit([](const auto &error) { return encodeValue(error); }, value);
}

sv1::OutputFormat Codec<sv1::OutputFormat>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "text") return sv1::TextFormat{};
  if (type == "json_schema") {
    sv1::JsonSchemaFormat out;
    out.schema = fields.required<std::map<std::string, Json>>("schema");
    out.retryCount = fields.has("retryCount") ? requiredCount(fields, "retryCount") : 2;
    return out;
  }
  fields.fail("type", "unknown output format");
}

Json Codec<sv1::OutputFormat>::encode(const sv1::OutputFormat &value) {
  return std::visit(
      [](const auto &format) {
        using T = std::decay_t<decltype(format)>;
        if constexpr (std::is_same_v<T, sv1::TextFormat>) {
          return Json{{"type", "text"}};
        } else {
          return Json{{"type", "json_schema"}, {"schema", encodeValue(format.schema)}, {"retryCount", format.retryCount}};
        }
      },
      value);
}

sv1::PartTime Codec<sv1::PartTime>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sv1::PartTime out;
  out.start = requiredCount(fields, "start");
  out.end = optionalCount(fields, "end");
  return out;
}

Json Codec<sv1::PartTime>::encode(const sv1::PartTime &value) {
  Json out = Json::object();
  out["start"] = value.start;
  put(out, "end", value.end);
  return out;
}

sv1::RangePoint Codec<sv1::RangePoint>::decode(const Json &value) {
  ObjectDecoder fields(value);
  return decodeRangePoint(fields);
}

Json Codec<sv1::RangePoint>::encode(const sv1::RangePoint &value) { return encodeRangePoint(value); }

sv1::Range Codec<sv1::Range>::decode(const Json &value) {
  ObjectDecoder fields(value);
  return decodeRange(fields);
}

Json Codec<sv1::Range>::encode(const sv1::Range &value) { return encodeRange(value); }

sv1::FileSourceText Codec<sv1::FileSourceText>::decode(const Json &value) {
  ObjectDecoder fields(value);
  return decodeSourceText(fields);
}

Json Codec<sv1::FileSourceText>::encode(const sv1::FileSourceText &value) { return encodeSourceText(value); }

sv1::FilePartSource Codec<sv1::FilePartSource>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "file") {
    sv1::FileSource out;
    out.text = fields.required<sv1::FileSourceText>("text");
    out.path = fields.required<std::string>("path");
    return out;
  }
  if (type == "symbol") {
    sv1::SymbolSource out;
    out.text = fields.required<sv1::FileSourceText>("text");
    out.path = fields.required<std::string>("path");
    out.range = fields.required<sv1::Range>("range");
    out.name = fields.required<std::string>("name");
    out.kind = requiredCount(fields, "kind");
    return out;
  }
  if (type == "resource") {
    sv1::ResourceSource out;
    out.text = fields.required<sv1::FileSourceText>("text");
    out.clientName = fields.required<std::string>("clientName");
    out.uri = fields.required<std::string>("uri");
    return out;
  }
  fields.fail("type", "unknown file part source");
}

Json Codec<sv1::FilePartSource>::encode(const sv1::FilePartSource &value) {
  return std::visit(
      [](const auto &source) {
        using T = std::decay_t<decltype(source)>;
        Json out = Json::object();
        out["text"] = encodeSourceText(source.text);
        if constexpr (std::is_same_v<T, sv1::FileSource>) {
          out["type"] = "file";
          out["path"] = source.path;
        } else if constexpr (std::is_same_v<T, sv1::SymbolSource>) {
          out["type"] = "symbol";
          out["path"] = source.path;
          out["range"] = encodeRange(source.range);
          out["name"] = source.name;
          out["kind"] = source.kind;
        } else {
          out["type"] = "resource";
          out["clientName"] = source.clientName;
          out["uri"] = source.uri;
        }
        return out;
      },
      value);
}

sv1::SourceRef Codec<sv1::SourceRef>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sv1::SourceRef out;
  out.value = fields.required<std::string>("value");
  out.start = requiredCount(fields, "start");
  out.end = requiredCount(fields, "end");
  return out;
}

Json Codec<sv1::SourceRef>::encode(const sv1::SourceRef &value) {
  return Json{{"value", value.value}, {"start", value.start}, {"end", value.end}};
}

sv1::SubtaskModel Codec<sv1::SubtaskModel>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sv1::SubtaskModel out;
  out.providerID = fields.required<std::string>("providerID");
  out.modelID = fields.required<std::string>("modelID");
  return out;
}

Json Codec<sv1::SubtaskModel>::encode(const sv1::SubtaskModel &value) {
  return Json{{"providerID", value.providerID}, {"modelID", value.modelID}};
}

sv1::Tokens Codec<sv1::Tokens>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sv1::Tokens out;
  out.total = fields.optional<double>("total");
  out.input = fields.required<double>("input");
  out.output = fields.required<double>("output");
  out.reasoning = fields.required<double>("reasoning");
  if (!fields.has("cache")) fields.fail("cache", "missing required property");
  ObjectDecoder cacheFields(fields.value().at("cache"), "cache");
  out.cache.read = cacheFields.required<double>("read");
  out.cache.write = cacheFields.required<double>("write");
  return out;
}

Json Codec<sv1::Tokens>::encode(const sv1::Tokens &value) {
  Json out = Json::object();
  put(out, "total", value.total);
  out["input"] = value.input;
  out["output"] = value.output;
  out["reasoning"] = value.reasoning;
  out["cache"] = Json{{"read", value.cache.read}, {"write", value.cache.write}};
  return out;
}

sv1::ToolState Codec<sv1::ToolState>::decode(const Json &value) { return decodeToolState(value); }

Json Codec<sv1::ToolState>::encode(const sv1::ToolState &value) { return encodeToolState(value); }

sv1::Part Codec<sv1::Part>::decode(const Json &value) { return decodePart(value); }

Json Codec<sv1::Part>::encode(const sv1::Part &value) { return encodePart(value); }

sv1::TextPartInput Codec<sv1::TextPartInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sv1::TextPartInput out;
  out.id = fields.optional<std::string>("id");
  if (out.id && !sv1::isValidPartID(*out.id)) fields.fail("id", "expected a prt part id");
  out.text = fields.required<std::string>("text");
  out.synthetic = fields.optional<bool>("synthetic");
  out.ignored = fields.optional<bool>("ignored");
  out.time = fields.optional<sv1::PartTime>("time");
  out.metadata = fields.optional<std::map<std::string, Json>>("metadata");
  return out;
}

Json Codec<sv1::TextPartInput>::encode(const sv1::TextPartInput &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  out["type"] = "text";
  out["text"] = value.text;
  put(out, "synthetic", value.synthetic);
  put(out, "ignored", value.ignored);
  put(out, "time", value.time);
  put(out, "metadata", value.metadata);
  return out;
}

sv1::FilePartInput Codec<sv1::FilePartInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sv1::FilePartInput out;
  out.id = fields.optional<std::string>("id");
  if (out.id && !sv1::isValidPartID(*out.id)) fields.fail("id", "expected a prt part id");
  out.mime = fields.required<std::string>("mime");
  out.filename = fields.optional<std::string>("filename");
  out.url = fields.required<std::string>("url");
  out.source = fields.optional<sv1::FilePartSource>("source");
  return out;
}

Json Codec<sv1::FilePartInput>::encode(const sv1::FilePartInput &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  out["type"] = "file";
  out["mime"] = value.mime;
  put(out, "filename", value.filename);
  out["url"] = value.url;
  put(out, "source", value.source);
  return out;
}

sv1::AgentPartInput Codec<sv1::AgentPartInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sv1::AgentPartInput out;
  out.id = fields.optional<std::string>("id");
  if (out.id && !sv1::isValidPartID(*out.id)) fields.fail("id", "expected a prt part id");
  out.name = fields.required<std::string>("name");
  out.source = fields.optional<sv1::SourceRef>("source");
  return out;
}

Json Codec<sv1::AgentPartInput>::encode(const sv1::AgentPartInput &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  out["type"] = "agent";
  out["name"] = value.name;
  put(out, "source", value.source);
  return out;
}

sv1::SubtaskPartInput Codec<sv1::SubtaskPartInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sv1::SubtaskPartInput out;
  out.id = fields.optional<std::string>("id");
  if (out.id && !sv1::isValidPartID(*out.id)) fields.fail("id", "expected a prt part id");
  out.prompt = fields.required<std::string>("prompt");
  out.description = fields.required<std::string>("description");
  out.agent = fields.required<std::string>("agent");
  out.model = fields.optional<sv1::SubtaskModel>("model");
  out.command = fields.optional<std::string>("command");
  return out;
}

Json Codec<sv1::SubtaskPartInput>::encode(const sv1::SubtaskPartInput &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  out["type"] = "subtask";
  out["prompt"] = value.prompt;
  out["description"] = value.description;
  out["agent"] = value.agent;
  put(out, "model", value.model);
  put(out, "command", value.command);
  return out;
}

sv1::Info Codec<sv1::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string role = fields.required<std::string>("role");
  if (role == "user") return decodeUser(fields);
  if (role == "assistant") return decodeAssistant(fields);
  fields.fail("role", "unknown message role");
}

Json Codec<sv1::Info>::encode(const sv1::Info &value) {
  return std::visit(
      [](const auto &message) {
        using T = std::decay_t<decltype(message)>;
        if constexpr (std::is_same_v<T, sv1::User>) {
          return encodeUser(message);
        } else {
          return encodeAssistant(message);
        }
      },
      value);
}

sv1::SessionInfo Codec<sv1::SessionInfo>::decode(const Json &value) {
  ObjectDecoder fields(value);
  sv1::SessionInfo out;
  out.id = fields.required<std::string>("id");
  requireSessionID(fields, "id", out.id);
  out.slug = fields.required<std::string>("slug");
  out.projectID = fields.required<std::string>("projectID");
  out.workspaceID = fields.optional<std::string>("workspaceID");
  if (out.workspaceID && !workspace_id::isValid(*out.workspaceID))
    fields.fail("workspaceID", "expected a wrk_ workspace id");
  out.directory = fields.required<std::string>("directory");
  out.path = fields.optional<std::string>("path");
  out.parentID = fields.optional<std::string>("parentID");
  if (out.parentID) requireSessionID(fields, "parentID", *out.parentID);
  if (fields.has("summary")) {
    ObjectDecoder summaryFields(fields.value().at("summary"), "summary");
    sv1::SessionSummary summary;
    summary.additions = summaryFields.required<double>("additions");
    summary.deletions = summaryFields.required<double>("deletions");
    summary.files = summaryFields.required<double>("files");
    summary.diffs = summaryFields.optional<std::vector<file_diff::LegacyInfo>>("diffs");
    out.summary = std::move(summary);
  }
  out.cost = fields.optional<double>("cost");
  if (fields.has("tokens")) {
    ObjectDecoder tokensFields(fields.value().at("tokens"), "tokens");
    sv1::SessionTokens tokens;
    tokens.input = tokensFields.required<double>("input");
    tokens.output = tokensFields.required<double>("output");
    tokens.reasoning = tokensFields.required<double>("reasoning");
    if (!tokensFields.has("cache")) tokensFields.fail("cache", "missing required property");
    ObjectDecoder cacheFields(tokensFields.value().at("cache"), "tokens.cache");
    tokens.cache.read = cacheFields.required<double>("read");
    tokens.cache.write = cacheFields.required<double>("write");
    out.tokens = tokens;
  }
  if (fields.has("share")) {
    ObjectDecoder shareFields(fields.value().at("share"), "share");
    out.share = sv1::SessionShare{shareFields.required<std::string>("url")};
  }
  out.title = fields.optional<std::string>("title");
  out.agent = fields.optional<std::string>("agent");
  if (fields.has("model")) {
    ObjectDecoder modelFields(fields.value().at("model"), "model");
    sv1::SessionModel model;
    model.id = modelFields.required<std::string>("id");
    model.providerID = modelFields.required<std::string>("providerID");
    model.variant = modelFields.optional<std::string>("variant");
    out.model = std::move(model);
  }
  out.version = fields.required<std::string>("version");
  out.metadata = fields.optional<std::map<std::string, Json>>("metadata");
  if (!fields.has("time")) fields.fail("time", "missing required property");
  ObjectDecoder timeFields(fields.value().at("time"), "time");
  out.time.created = requiredCount(timeFields, "created");
  out.time.updated = requiredCount(timeFields, "updated");
  out.time.compacting = optionalCount(timeFields, "compacting");
  out.time.archived = timeFields.optional<double>("archived");
  out.permission = fields.optional<permission_v1::Ruleset>("permission");
  if (fields.has("revert")) {
    ObjectDecoder revertFields(fields.value().at("revert"), "revert");
    sv1::SessionRevert revert;
    revert.messageID = revertFields.required<std::string>("messageID");
    if (!sv1::isValidMessageID(revert.messageID)) revertFields.fail("messageID", "expected a msg message id");
    revert.partID = revertFields.optional<std::string>("partID");
    if (revert.partID && !sv1::isValidPartID(*revert.partID)) revertFields.fail("partID", "expected a prt part id");
    revert.snapshot = revertFields.optional<std::string>("snapshot");
    revert.diff = revertFields.optional<std::string>("diff");
    out.revert = std::move(revert);
  }
  return out;
}

Json Codec<sv1::SessionInfo>::encode(const sv1::SessionInfo &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["slug"] = value.slug;
  out["projectID"] = value.projectID;
  put(out, "workspaceID", value.workspaceID);
  out["directory"] = value.directory;
  put(out, "path", value.path);
  put(out, "parentID", value.parentID);
  if (value.summary) {
    Json summary = Json::object();
    summary["additions"] = value.summary->additions;
    summary["deletions"] = value.summary->deletions;
    summary["files"] = value.summary->files;
    put(summary, "diffs", value.summary->diffs);
    out["summary"] = std::move(summary);
  }
  put(out, "cost", value.cost);
  if (value.tokens) {
    Json tokens = Json::object();
    tokens["input"] = value.tokens->input;
    tokens["output"] = value.tokens->output;
    tokens["reasoning"] = value.tokens->reasoning;
    tokens["cache"] = Json{{"read", value.tokens->cache.read}, {"write", value.tokens->cache.write}};
    out["tokens"] = std::move(tokens);
  }
  if (value.share) out["share"] = Json{{"url", value.share->url}};
  put(out, "title", value.title);
  put(out, "agent", value.agent);
  if (value.model) {
    Json model = Json::object();
    model["id"] = value.model->id;
    model["providerID"] = value.model->providerID;
    put(model, "variant", value.model->variant);
    out["model"] = std::move(model);
  }
  out["version"] = value.version;
  put(out, "metadata", value.metadata);
  Json time = Json::object();
  time["created"] = value.time.created;
  time["updated"] = value.time.updated;
  put(time, "compacting", value.time.compacting);
  put(time, "archived", value.time.archived);
  out["time"] = std::move(time);
  put(out, "permission", value.permission);
  if (value.revert) {
    Json revert = Json::object();
    revert["messageID"] = value.revert->messageID;
    put(revert, "partID", value.revert->partID);
    put(revert, "snapshot", value.revert->snapshot);
    put(revert, "diff", value.revert->diff);
    out["revert"] = std::move(revert);
  }
  return out;
}

}  // namespace lazycode::schema
