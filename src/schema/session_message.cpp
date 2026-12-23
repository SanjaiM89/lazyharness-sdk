#include "schema/session_message.hpp"

#include <type_traits>

#include "schema/identifier.hpp"

namespace lazycode::schema::session_message {

bool isValidID(std::string_view value) { return value.starts_with("msg_"); }

ID createID() { return "msg_" + identifier::ascending(); }

ID fromEvent(const std::string &eventID) {
  if (eventID.starts_with("evt_")) return "msg_" + eventID.substr(4);
  return eventID;
}

std::string_view toString(CompactionReason value) { return value == CompactionReason::auto_ ? "auto" : "manual"; }

std::string_view toString(IdleOutcome value) {
  switch (value) {
    case IdleOutcome::succeeded: return "succeeded";
    case IdleOutcome::failed: return "failed";
    case IdleOutcome::interrupted: return "interrupted";
  }
  return "succeeded";
}

}  // namespace lazycode::schema::session_message

namespace lazycode::schema {
namespace sm = session_message;

namespace {

using JsonMap = std::map<std::string, Json>;

std::optional<Json> optionalJson(ObjectDecoder &fields, std::string_view key) {
  if (!fields.has(key)) return std::nullopt;
  return Codec<Json>::decode(fields.value().at(std::string(key)));
}

sm::Base decodeBase(ObjectDecoder &fields) {
  sm::Base out;
  out.id = fields.required<std::string>("id");
  if (!sm::isValidID(out.id)) fields.fail("id", "expected a msg_ message id");
  out.metadata = fields.optional<sm::Metadata>("metadata");
  if (!fields.has("time")) fields.fail("time", "missing required property");
  const Json time = fields.value().at("time");
  ObjectDecoder timeFields(time);
  out.time.created = timeFields.required<double>("created");
  return out;
}

Json encodeBase(const sm::Base &value) {
  Json out = Json::object();
  out["id"] = value.id;
  put(out, "metadata", value.metadata);
  out["time"] = Json{{"created", value.time.created}};
  return out;
}

sm::User decodeUser(ObjectDecoder &fields) {
  sm::User out;
  out.base = decodeBase(fields);
  out.prompt.text = fields.required<std::string>("text");
  out.prompt.files = fields.optional<std::vector<prompt::FileAttachment>>("files");
  out.prompt.agents = fields.optional<std::vector<prompt::AgentAttachment>>("agents");
  out.prompt.skills = fields.optional<std::vector<prompt::SkillAttachment>>("skills");
  return out;
}

Json encodeUser(const sm::User &value) {
  Json out = encodeBase(value.base);
  out["text"] = value.prompt.text;
  put(out, "files", value.prompt.files);
  put(out, "agents", value.prompt.agents);
  put(out, "skills", value.prompt.skills);
  return out;
}

sm::MediaUser decodeMediaUser(ObjectDecoder &fields) {
  sm::MediaUser out;
  out.base = decodeBase(fields);
  out.text = fields.required<std::string>("text");
  out.files = fields.optional<std::vector<prompt::Attachment>>("files");
  out.agents = fields.optional<std::vector<prompt::AgentAttachment>>("agents");
  out.skills = fields.optional<std::vector<prompt::SkillAttachment>>("skills");
  return out;
}

Json encodeMediaUser(const sm::MediaUser &value) {
  Json out = encodeBase(value.base);
  out["text"] = value.text;
  put(out, "files", value.files);
  put(out, "agents", value.agents);
  put(out, "skills", value.skills);
  return out;
}

sm::LocationSwitched decodeLocationSwitched(ObjectDecoder &fields) {
  sm::LocationSwitched out;
  out.base = decodeBase(fields);
  out.location = fields.required<location::Ref>("location");
  out.projectID = fields.optional<std::string>("projectID");
  out.subpath = fields.optional<std::string>("subpath");
  if (fields.has("previous")) {
    ObjectDecoder previousFields(fields.value().at("previous"));
    sm::SwitchedPlace previous;
    previous.location = previousFields.required<location::Ref>("location");
    previous.projectID = previousFields.optional<std::string>("projectID");
    previous.subpath = previousFields.optional<std::string>("subpath");
    out.previous = std::move(previous);
  }
  return out;
}

Json encodeLocationSwitched(const sm::LocationSwitched &value) {
  Json out = encodeBase(value.base);
  out["type"] = "location-switched";
  out["location"] = encodeValue(value.location);
  put(out, "projectID", value.projectID);
  put(out, "subpath", value.subpath);
  if (value.previous) {
    Json previous = Json{{"location", encodeValue(value.previous->location)}};
    put(previous, "projectID", value.previous->projectID);
    put(previous, "subpath", value.previous->subpath);
    out["previous"] = std::move(previous);
  }
  return out;
}

sm::Shell decodeShell(ObjectDecoder &fields) {
  sm::Shell out;
  out.base = decodeBase(fields);
  out.shellID = fields.required<std::string>("shellID");
  if (!shell::isValidID(out.shellID)) fields.fail("shellID", "expected a sh shell id");
  out.command = fields.required<std::string>("command");
  out.status = fields.required<shell::Status>("status");
  out.exit = fields.optional<double>("exit");
  out.output = fields.optional<shell::Output>("output");
  if (!fields.has("time")) fields.fail("time", "missing required property");
  const Json time = fields.value().at("time");
  ObjectDecoder timeFields(time);
  out.base.time.created = timeFields.required<double>("created");
  out.completed = timeFields.optional<double>("completed");
  return out;
}

Json encodeShell(const sm::Shell &value) {
  Json out = encodeBase(value.base);
  out["type"] = "shell";
  out["shellID"] = value.shellID;
  out["command"] = value.command;
  out["status"] = shell::toString(value.status);
  put(out, "exit", value.exit);
  put(out, "output", value.output);
  out["time"] = Json::object();
  out["time"]["created"] = value.base.time.created;
  put(out["time"], "completed", value.completed);
  return out;
}

sm::ToolState decodeToolState(const Json &value) {
  ObjectDecoder fields(value);
  const std::string status = fields.required<std::string>("status");
  if (status == "streaming") {
    sm::ToolStateStreaming out;
    out.input = fields.required<std::string>("input");
    return out;
  }
  if (status == "running") {
    sm::ToolStateRunning out;
    out.input = fields.required<JsonMap>("input");
    out.metadata = fields.required<JsonMap>("metadata");
    out.data = optionalJson(fields, "data");
    return out;
  }
  if (status == "completed") {
    sm::ToolStateCompleted out;
    out.input = fields.required<JsonMap>("input");
    out.content = fields.required<std::vector<tool::Content>>("content");
    if (out.content.empty()) fields.fail("content", "expected at least one item");
    out.metadata = fields.optional<JsonMap>("metadata");
    return out;
  }
  if (status == "error") {
    sm::ToolStateError out;
    out.input = fields.required<JsonMap>("input");
    out.error = fields.required<session_error::Error>("error");
    out.content = fields.optional<std::vector<tool::Content>>("content");
    if (out.content && out.content->empty()) fields.fail("content", "expected at least one item");
    out.metadata = fields.optional<JsonMap>("metadata");
    return out;
  }
  fields.fail("status", "unknown tool state");
}

Json encodeToolState(const sm::ToolState &value) {
  return std::visit(
      [](const auto &state) {
        using T = std::decay_t<decltype(state)>;
        Json out = Json::object();
        if constexpr (std::is_same_v<T, sm::ToolStateStreaming>) {
          out["status"] = "streaming";
          out["input"] = state.input;
        } else if constexpr (std::is_same_v<T, sm::ToolStateRunning>) {
          out["status"] = "running";
          out["input"] = state.input;
          out["metadata"] = state.metadata;
          if (state.data) out["data"] = *state.data;
        } else if constexpr (std::is_same_v<T, sm::ToolStateCompleted>) {
          out["status"] = "completed";
          out["input"] = state.input;
          out["content"] = encodeValue(state.content);
          put(out, "metadata", state.metadata);
        } else {
          out["status"] = "error";
          out["input"] = state.input;
          out["error"] = encodeValue(state.error);
          put(out, "content", state.content);
          put(out, "metadata", state.metadata);
        }
        return out;
      },
      value);
}

sm::AssistantTool decodeAssistantTool(ObjectDecoder &fields) {
  sm::AssistantTool out;
  out.id = fields.required<std::string>("id");
  out.name = fields.required<std::string>("name");
  out.executed = fields.optional<bool>("executed");
  out.native = fields.optional<sm::Native>("native");
  out.state = fields.required<sm::ToolState>("state");
  if (!fields.has("time")) fields.fail("time", "missing required property");
  const Json time = fields.value().at("time");
  ObjectDecoder timeFields(time);
  out.time.created = timeFields.required<double>("created");
  out.time.ran = timeFields.optional<double>("ran");
  out.time.completed = timeFields.optional<double>("completed");
  return out;
}

Json encodeAssistantTool(const sm::AssistantTool &value) {
  Json out = Json::object();
  out["type"] = "tool";
  out["id"] = value.id;
  out["name"] = value.name;
  put(out, "executed", value.executed);
  put(out, "native", value.native);
  out["state"] = encodeValue(value.state);
  Json time = Json::object();
  time["created"] = value.time.created;
  put(time, "ran", value.time.ran);
  put(time, "completed", value.time.completed);
  out["time"] = std::move(time);
  return out;
}

sm::AssistantContent decodeAssistantContent(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "text") {
    sm::AssistantText out;
    out.text = fields.required<std::string>("text");
    out.native = fields.optional<sm::Native>("native");
    return out;
  }
  if (type == "reasoning") {
    sm::AssistantReasoning out;
    out.text = fields.required<std::string>("text");
    out.native = fields.optional<sm::Native>("native");
    if (fields.has("time")) {
      const Json time = fields.value().at("time");
      ObjectDecoder timeFields(time);
      sm::AssistantReasoning::Time parsed;
      parsed.created = timeFields.required<double>("created");
      parsed.completed = timeFields.optional<double>("completed");
      out.time = parsed;
    }
    return out;
  }
  if (type == "tool") return decodeAssistantTool(fields);
  fields.fail("type", "unknown assistant content type");
}

Json encodeAssistantContent(const sm::AssistantContent &value) {
  return std::visit(
      [](const auto &item) {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, sm::AssistantText>) {
          Json out = Json::object();
          out["type"] = "text";
          out["text"] = item.text;
          put(out, "native", item.native);
          return out;
        } else if constexpr (std::is_same_v<T, sm::AssistantReasoning>) {
          Json out = Json::object();
          out["type"] = "reasoning";
          out["text"] = item.text;
          put(out, "native", item.native);
          if (item.time) {
            Json time = Json::object();
            time["created"] = item.time->created;
            put(time, "completed", item.time->completed);
            out["time"] = std::move(time);
          }
          return out;
        } else {
          return encodeAssistantTool(item);
        }
      },
      value);
}

sm::Assistant decodeAssistant(ObjectDecoder &fields) {
  sm::Assistant out;
  out.base = decodeBase(fields);
  out.agent = fields.required<std::string>("agent");
  out.model = fields.required<model::Ref>("model");
  out.credentialID = fields.optional<std::string>("credentialID");
  out.content = fields.required<std::vector<sm::AssistantContent>>("content");
  if (fields.has("snapshot")) {
    ObjectDecoder snapshotFields(fields.value().at("snapshot"));
    sm::AssistantSnapshot snapshot;
    snapshot.start = snapshotFields.optional<std::string>("start");
    snapshot.end = snapshotFields.optional<std::string>("end");
    snapshot.files = snapshotFields.optional<std::vector<std::string>>("files");
    out.snapshot = std::move(snapshot);
  }
  out.finish = fields.optional<llm::FinishReason>("finish");
  out.rawFinish = fields.optional<std::string>("rawFinish");
  out.native = fields.optional<sm::Native>("native");
  out.cost = fields.optional<double>("cost");
  out.tokens = fields.optional<token_usage::Info>("tokens");
  out.error = fields.optional<session_error::Error>("error");
  if (fields.has("retry")) {
    ObjectDecoder retryFields(fields.value().at("retry"));
    sm::AssistantRetry retry;
    retry.attempt = retryFields.required<int64_t>("attempt");
    if (retry.attempt <= 0) retryFields.fail("attempt", "expected a positive integer");
    retry.at = retryFields.required<double>("at");
    retry.error = retryFields.required<session_error::Error>("error");
    out.retry = std::move(retry);
  }
  if (!fields.has("time")) fields.fail("time", "missing required property");
  const Json time = fields.value().at("time");
  ObjectDecoder timeFields(time);
  out.time.created = timeFields.required<double>("created");
  out.time.firstToken = timeFields.optional<double>("firstToken");
  out.time.streamed = timeFields.optional<double>("streamed");
  out.time.completed = timeFields.optional<double>("completed");
  return out;
}

Json encodeAssistant(const sm::Assistant &value) {
  Json out = encodeBase(value.base);
  out["type"] = "assistant";
  out["agent"] = value.agent;
  out["model"] = encodeValue(value.model);
  put(out, "credentialID", value.credentialID);
  out["content"] = encodeValue(value.content);
  if (value.snapshot) {
    Json snapshot = Json::object();
    put(snapshot, "start", value.snapshot->start);
    put(snapshot, "end", value.snapshot->end);
    put(snapshot, "files", value.snapshot->files);
    out["snapshot"] = std::move(snapshot);
  }
  put(out, "finish", value.finish);
  put(out, "rawFinish", value.rawFinish);
  put(out, "native", value.native);
  put(out, "cost", value.cost);
  put(out, "tokens", value.tokens);
  put(out, "error", value.error);
  if (value.retry) {
    Json retry = Json::object();
    retry["attempt"] = value.retry->attempt;
    retry["at"] = value.retry->at;
    retry["error"] = encodeValue(value.retry->error);
    out["retry"] = std::move(retry);
  }
  Json time = Json::object();
  time["created"] = value.time.created;
  put(time, "firstToken", value.time.firstToken);
  put(time, "streamed", value.time.streamed);
  put(time, "completed", value.time.completed);
  out["time"] = std::move(time);
  return out;
}

sm::Compaction decodeCompaction(ObjectDecoder &fields) {
  const std::string status = fields.required<std::string>("status");
  if (status == "running") {
    sm::CompactionRunning out;
    out.base = decodeBase(fields);
    const std::string reason = fields.required<std::string>("reason");
    out.reason = reason == "auto" ? sm::CompactionReason::auto_ : sm::CompactionReason::manual;
    if (reason != "auto" && reason != "manual") fields.fail("reason", "unknown compaction reason");
    out.summary = fields.required<std::string>("summary");
    return out;
  }
  if (status == "completed") {
    sm::CompactionCompleted out;
    out.base = decodeBase(fields);
    const std::string reason = fields.required<std::string>("reason");
    out.reason = reason == "auto" ? sm::CompactionReason::auto_ : sm::CompactionReason::manual;
    if (reason != "auto" && reason != "manual") fields.fail("reason", "unknown compaction reason");
    out.model = fields.optional<model::Ref>("model");
    out.credentialID = fields.optional<std::string>("credentialID");
    out.native = fields.optional<sm::Native>("native");
    out.summary = fields.required<std::string>("summary");
    out.cost = fields.optional<double>("cost");
    out.tokens = fields.optional<token_usage::Info>("tokens");
    return out;
  }
  if (status == "failed") {
    sm::CompactionFailed out;
    out.base = decodeBase(fields);
    const std::string reason = fields.required<std::string>("reason");
    out.reason = reason == "auto" ? sm::CompactionReason::auto_ : sm::CompactionReason::manual;
    if (reason != "auto" && reason != "manual") fields.fail("reason", "unknown compaction reason");
    out.error = fields.required<session_error::Error>("error");
    out.cost = fields.optional<double>("cost");
    out.tokens = fields.optional<token_usage::Info>("tokens");
    return out;
  }
  fields.fail("status", "unknown compaction status");
}

Json encodeCompaction(const sm::Compaction &value) {
  return std::visit(
      [](const auto &item) {
        using T = std::decay_t<decltype(item)>;
        Json out = encodeBase(item.base);
        out["type"] = "compaction";
        if constexpr (std::is_same_v<T, sm::CompactionRunning>) {
          out["status"] = "running";
          out["reason"] = sm::toString(item.reason);
          out["summary"] = item.summary;
        } else if constexpr (std::is_same_v<T, sm::CompactionCompleted>) {
          out["status"] = "completed";
          out["reason"] = sm::toString(item.reason);
          put(out, "model", item.model);
          put(out, "credentialID", item.credentialID);
          put(out, "native", item.native);
          out["summary"] = item.summary;
          put(out, "cost", item.cost);
          put(out, "tokens", item.tokens);
        } else {
          out["status"] = "failed";
          out["reason"] = sm::toString(item.reason);
          out["error"] = encodeValue(item.error);
          put(out, "cost", item.cost);
          put(out, "tokens", item.tokens);
        }
        return out;
      },
      value);
}

sm::Idle decodeIdle(ObjectDecoder &fields) {
  sm::Idle out;
  out.base = decodeBase(fields);
  const std::string outcome = fields.required<std::string>("outcome");
  if (outcome == "succeeded") {
    out.outcome = sm::IdleOutcome::succeeded;
  } else if (outcome == "failed") {
    out.outcome = sm::IdleOutcome::failed;
  } else if (outcome == "interrupted") {
    out.outcome = sm::IdleOutcome::interrupted;
  } else {
    fields.fail("outcome", "unknown idle outcome");
  }
  out.error = fields.optional<session_error::Error>("error");
  return out;
}

Json encodeIdle(const sm::Idle &value) {
  Json out = encodeBase(value.base);
  out["type"] = "idle";
  out["outcome"] = sm::toString(value.outcome);
  put(out, "error", value.error);
  return out;
}

sm::Info decodeInfo(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "agent-switched") {
    sm::AgentSelected out;
    out.base = decodeBase(fields);
    out.agent = fields.required<std::string>("agent");
    out.previous = fields.optional<std::string>("previous");
    return out;
  }
  if (type == "model-switched") {
    sm::ModelSelected out;
    out.base = decodeBase(fields);
    out.model = fields.required<model::Ref>("model");
    out.previous = fields.optional<model::Ref>("previous");
    return out;
  }
  if (type == "location-switched") return decodeLocationSwitched(fields);
  if (type == "user") return decodeUser(fields);
  if (type == "synthetic") {
    sm::Synthetic out;
    out.base = decodeBase(fields);
    out.text = fields.required<std::string>("text");
    out.description = fields.optional<std::string>("description");
    return out;
  }
  if (type == "system") {
    sm::System out;
    out.base = decodeBase(fields);
    out.text = fields.required<std::string>("text");
    out.description = fields.optional<std::string>("description");
    return out;
  }
  if (type == "skill") {
    sm::Skill out;
    out.base = decodeBase(fields);
    out.skill = fields.required<std::string>("skill");
    out.name = fields.required<std::string>("name");
    out.text = fields.required<std::string>("text");
    return out;
  }
  if (type == "shell") return decodeShell(fields);
  if (type == "assistant") return decodeAssistant(fields);
  if (type == "compaction") return decodeCompaction(fields);
  if (type == "idle") return decodeIdle(fields);
  fields.fail("type", "unknown message type");
}

sm::MediaInfo decodeMediaInfo(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "user") return decodeMediaUser(fields);
  // Everything except the user message is shared with Info.
  if (type == "agent-switched") {
    sm::AgentSelected out;
    out.base = decodeBase(fields);
    out.agent = fields.required<std::string>("agent");
    out.previous = fields.optional<std::string>("previous");
    return out;
  }
  if (type == "model-switched") {
    sm::ModelSelected out;
    out.base = decodeBase(fields);
    out.model = fields.required<model::Ref>("model");
    out.previous = fields.optional<model::Ref>("previous");
    return out;
  }
  if (type == "location-switched") return decodeLocationSwitched(fields);
  if (type == "synthetic") {
    sm::Synthetic out;
    out.base = decodeBase(fields);
    out.text = fields.required<std::string>("text");
    out.description = fields.optional<std::string>("description");
    return out;
  }
  if (type == "system") {
    sm::System out;
    out.base = decodeBase(fields);
    out.text = fields.required<std::string>("text");
    out.description = fields.optional<std::string>("description");
    return out;
  }
  if (type == "skill") {
    sm::Skill out;
    out.base = decodeBase(fields);
    out.skill = fields.required<std::string>("skill");
    out.name = fields.required<std::string>("name");
    out.text = fields.required<std::string>("text");
    return out;
  }
  if (type == "shell") return decodeShell(fields);
  if (type == "assistant") return decodeAssistant(fields);
  if (type == "compaction") return decodeCompaction(fields);
  if (type == "idle") return decodeIdle(fields);
  fields.fail("type", "unknown message type");
}

template <class Message>
Json encodeMessage(const Message &value) {
  Json out = Json::object();
  std::visit(
      [&out](const auto &item) {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, sm::AgentSelected>) {
          out = encodeBase(item.base);
          out["type"] = "agent-switched";
          out["agent"] = item.agent;
          put(out, "previous", item.previous);
        } else if constexpr (std::is_same_v<T, sm::ModelSelected>) {
          out = encodeBase(item.base);
          out["type"] = "model-switched";
          out["model"] = encodeValue(item.model);
          put(out, "previous", item.previous);
        } else if constexpr (std::is_same_v<T, sm::LocationSwitched>) {
          out = encodeLocationSwitched(item);
        } else if constexpr (std::is_same_v<T, sm::User>) {
          out = encodeUser(item);
          out["type"] = "user";
        } else if constexpr (std::is_same_v<T, sm::MediaUser>) {
          out = encodeMediaUser(item);
          out["type"] = "user";
        } else if constexpr (std::is_same_v<T, sm::Synthetic>) {
          out = encodeBase(item.base);
          out["type"] = "synthetic";
          out["text"] = item.text;
          put(out, "description", item.description);
        } else if constexpr (std::is_same_v<T, sm::System>) {
          out = encodeBase(item.base);
          out["type"] = "system";
          out["text"] = item.text;
          put(out, "description", item.description);
        } else if constexpr (std::is_same_v<T, sm::Skill>) {
          out = encodeBase(item.base);
          out["type"] = "skill";
          out["skill"] = item.skill;
          out["name"] = item.name;
          out["text"] = item.text;
        } else if constexpr (std::is_same_v<T, sm::Shell>) {
          out = encodeShell(item);
        } else if constexpr (std::is_same_v<T, sm::Assistant>) {
          out = encodeAssistant(item);
        } else if constexpr (std::is_same_v<T, sm::Compaction>) {
          out = encodeCompaction(item);
        } else if constexpr (std::is_same_v<T, sm::Idle>) {
          out = encodeIdle(item);
        }
      },
      value);
  return out;
}

}  // namespace

sm::CompactionReason Codec<sm::CompactionReason>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "auto") return sm::CompactionReason::auto_;
  if (text == "manual") return sm::CompactionReason::manual;
  detail::mismatch("a compaction reason", value);
}

Json Codec<sm::CompactionReason>::encode(sm::CompactionReason value) {
  return std::string(sm::toString(value));
}

sm::ToolState Codec<sm::ToolState>::decode(const Json &value) { return decodeToolState(value); }

Json Codec<sm::ToolState>::encode(const sm::ToolState &value) { return encodeToolState(value); }

sm::AssistantContent Codec<sm::AssistantContent>::decode(const Json &value) {
  return decodeAssistantContent(value);
}

Json Codec<sm::AssistantContent>::encode(const sm::AssistantContent &value) {
  return encodeAssistantContent(value);
}

sm::Compaction Codec<sm::Compaction>::decode(const Json &value) {
  ObjectDecoder fields(value);
  return decodeCompaction(fields);
}

Json Codec<sm::Compaction>::encode(const sm::Compaction &value) { return encodeCompaction(value); }

sm::Info Codec<sm::Info>::decode(const Json &value) { return decodeInfo(value); }

Json Codec<sm::Info>::encode(const sm::Info &value) { return encodeMessage(value); }

sm::MediaInfo Codec<sm::MediaInfo>::decode(const Json &value) { return decodeMediaInfo(value); }

Json Codec<sm::MediaInfo>::encode(const sm::MediaInfo &value) { return encodeMessage(value); }

}  // namespace lazycode::schema
