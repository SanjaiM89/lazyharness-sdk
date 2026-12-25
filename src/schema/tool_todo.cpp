#include "schema/tool_todo.hpp"

#include <algorithm>

namespace lazycode::schema::tool_todo {

const std::string &description() {
  static const std::string value =
      "Create and update a todo list for the current session. The user sees it as your working plan.\n"
      "\n"
      "Use it proactively when a task has 3 or more distinct steps, or when the user gives several tasks or asks for a "
      "todo list. Skip it for a single simple task or a purely conversational request. When in doubt, use it.\n"
      "\n"
      "- Send the full list on every call; it replaces the previous one.\n"
      "- Mark items `in_progress` when you start them and `completed` as soon as they're actually done.\n"
      "- Only call it when the list changes.";
  return value;
}

std::string_view toString(Status status) {
  switch (status) {
    case Status::pending: return "pending";
    case Status::in_progress: return "in_progress";
    case Status::completed: return "completed";
    case Status::cancelled: return "cancelled";
  }
  return "pending";
}

std::optional<Status> statusFromString(std::string_view value) {
  if (value == "pending") return Status::pending;
  if (value == "in_progress") return Status::in_progress;
  if (value == "completed") return Status::completed;
  if (value == "cancelled") return Status::cancelled;
  return std::nullopt;
}

const Json &inputSchema() {
  static const Json schema = [] {
    Json status = Json::object();
    status["type"] = "string";
    status["enum"] = Json::array({"pending", "in_progress", "completed", "cancelled"});
    status["description"] = "Current status of the task: pending, in_progress, completed, cancelled";

    Json content = Json::object();
    content["type"] = "string";
    content["description"] = "Brief description of the task";

    Json properties = Json::object();
    properties["content"] = std::move(content);
    properties["status"] = std::move(status);

    Json items = Json::object();
    items["type"] = "object";
    items["properties"] = std::move(properties);
    items["required"] = Json::array({"content", "status"});
    items["additionalProperties"] = false;

    Json todos = Json::object();
    todos["type"] = "array";
    todos["description"] = "The updated todo list";
    todos["items"] = std::move(items);

    Json schemaProperties = Json::object();
    schemaProperties["todos"] = std::move(todos);

    Json out = Json::object();
    out["type"] = "object";
    out["properties"] = std::move(schemaProperties);
    out["required"] = Json::array({"todos"});
    out["additionalProperties"] = false;
    return out;
  }();
  return schema;
}

std::string summarize(const std::vector<Info> &todos) {
  if (todos.empty()) return "Todos cleared";
  const auto count = [&](Status status) {
    return static_cast<int64_t>(std::count_if(todos.begin(), todos.end(),
                                              [status](const Info &todo) { return todo.status == status; }));
  };
  std::string counts = std::to_string(count(Status::completed)) + "/" + std::to_string(todos.size()) + " completed";
  if (const auto inProgress = count(Status::in_progress); inProgress > 0) {
    counts += ", " + std::to_string(inProgress) + " in progress";
  }
  if (const auto pending = count(Status::pending); pending > 0) {
    counts += ", " + std::to_string(pending) + " pending";
  }
  if (const auto cancelled = count(Status::cancelled); cancelled > 0) {
    counts += ", " + std::to_string(cancelled) + " cancelled";
  }
  std::string active;
  for (const auto &todo : todos) {
    if (todo.status != Status::in_progress) continue;
    if (!active.empty()) active += ", ";
    active += Json(todo.content).dump();
  }
  std::string result = "Todos updated: " + counts;
  if (!active.empty()) result += ". In progress: " + active;
  return result;
}

Execution execute(const Input &input) {
  return Execution{
      .output = Output{.todos = input.todos},
      .content = summarize(input.todos),
      .metadata = Json{{"todos", encodeValue(input.todos)}},
  };
}

}  // namespace lazycode::schema::tool_todo

namespace lazycode::schema {
namespace tt = tool_todo;

tt::Status Codec<tt::Status>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto status = tt::statusFromString(text);
  if (!status) detail::mismatch("a todo status", value);
  return *status;
}

Json Codec<tt::Status>::encode(tt::Status value) { return std::string(tt::toString(value)); }

tt::Info Codec<tt::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  tt::Info out;
  out.content = fields.required<std::string>("content");
  out.status = fields.required<tt::Status>("status");
  return out;
}

Json Codec<tt::Info>::encode(const tt::Info &value) {
  Json out = Json::object();
  out["content"] = value.content;
  out["status"] = encodeValue(value.status);
  return out;
}

tt::Input Codec<tt::Input>::decode(const Json &value) {
  ObjectDecoder fields(value);
  tt::Input out;
  out.todos = fields.required<std::vector<tt::Info>>("todos");
  return out;
}

Json Codec<tt::Input>::encode(const tt::Input &value) {
  return Json{{"todos", encodeValue(value.todos)}};
}

tt::Output Codec<tt::Output>::decode(const Json &value) {
  ObjectDecoder fields(value);
  tt::Output out;
  out.todos = fields.required<std::vector<tt::Info>>("todos");
  return out;
}

Json Codec<tt::Output>::encode(const tt::Output &value) {
  return Json{{"todos", encodeValue(value.todos)}};
}

}  // namespace lazycode::schema
