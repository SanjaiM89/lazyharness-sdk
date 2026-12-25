#include "schema/codemode_agents.hpp"

#include <map>
#include <utility>

#include "util/js_text.hpp"

namespace lazycode::schema::codemode_agents {

namespace inst = ::lazycode::util::instructions;

namespace {

std::set<std::string> &openWorkers() {
  static std::set<std::string> value;
  return value;
}

std::map<std::string, int> &stoppingCounts() {
  static std::map<std::string, int> value;
  return value;
}

const Json *member(const Json &object, std::string_view key) {
  if (!object.is_object()) return nullptr;
  const auto found = object.find(std::string(key));
  if (found == object.end()) return nullptr;
  return &*found;
}

}  // namespace

const char *guideText() {
  return R"LC_GUIDE(## agent(), agent.start() and llm() in Code Mode

Inside `execute`, these globals accept an optional options object. Unknown keys are errors.
- `await agent(prompt, { schema?, agent?, model?, label?, retries? })` runs one child with tools and no parent history, waits for it, and returns its final text or a value checked against `schema` (a JSON Schema object). The child is a full subagent run; `agent()` stops anything it left running when the call ends.
- `const w = await agent.start({ agent?, model?, label? })` starts a reusable worker that keeps its history for this script. `await w.ask(message, { schema?, retries? })` runs one turn and returns its reply, or a value checked against `schema`. `w.id` is its transcript ID. `await w.jobs()` lists its running background jobs as `{ id, kind: "shell" | "codemode", title, command?, status: "running", startedAt }`. `await w.stop()` interrupts active and queued work but leaves the handle open; `await w.close()` disposes of it.
- `await llm(prompt, { schema?, system?, model?, label?, retries? })` makes one stateless model call with no tools or history. Without `schema` it returns text; with `schema` it returns the checked value, so do not parse it. Use it to classify, extract, summarize or judge text the script already has.

`agent` is the subagent role (`"general"` by default, `"explore"` for read-only work). `model` is `"providerID/modelID"` or `"providerID/modelID#variant"`; omit it to inherit, and find ids and variants with `tools.opencode.models`. `label` titles the call's progress row and any child session, not the prompt. `system` is an instruction separate from `prompt`. `retries` allows 0–3 extra attempts on failure. Use it instead of a manual retry loop. After any usage or rate limit, no more calls start. Read a small shared file once and include it in worker prompts instead of having each worker read it.

Reuse one worker when later turns need earlier context:
```js
const w = await agent.start({ agent: "explore", label: "docs" })
try {
  const names = await w.ask("Find documented features", {
    schema: { type: "array", items: { type: "string" } },
  })
  if (!names.length) return []
  return await w.ask(`Explain ${names[0]}`, { retries: 2 })
} finally {
  await w.close()
}
```

A worker belongs to the script that started it. It closes when that script ends, including failure or interruption; a script that moves to the background keeps its workers until it finishes. Closed workers stay readable in history but cannot be prompted, so do not keep a handle for a later script.

Independent calls run together when started before awaiting. When some may fail, keep each item's identity and skip its dependent work on rejection:
```js
const settled = await Promise.allSettled(items.map((item) => agent(`Review ${item.id}`, { label: item.id })))
return settled.map((r, i) => r.status === "fulfilled" ? { item: items[i], reply: r.value } : { failed: items[i].id })
```
If a later required step fails, return the requested failure value or propagate it rather than an earlier answer. Await every call whose result or cleanup matters. The `codemode-agents` skill has advanced fan-out, verification and reuse patterns.)LC_GUIDE";
}

const char *llmOnlyGuideText() {
  return R"LC_LLM_GUIDE(## llm() in Code Mode

Scripts you run with `execute` also have this global:
- `await llm(prompt, { schema?, system?, model?, label?, retries? })` makes one model call with no tools or history. Without `schema` it returns text; with `schema` it returns the value checked against that JSON Schema, so do not parse it. `system` is an instruction separate from `prompt`. Without a `#variant`, `llm()` prefers the model's `low` variant, then `minimal`, then `none`, when available; pass `model: "providerID/modelID#variant"` to choose another, using `tools.opencode.models` for ids and variants. `label` titles the call in progress. `retries` allows 0–3 extra attempts on failure. Use it for text the script already has. After any usage or rate limit, no more calls start.)LC_LLM_GUIDE";
}

std::string_view guide() { return guideText(); }
std::string_view llmOnlyGuide() { return llmOnlyGuideText(); }

std::optional<SessionMarker> sessionMarker(const std::string &sessionID,
                                           const std::optional<Metadata> &metadata) {
  if (!metadata) return std::nullopt;
  const auto found = metadata->find(std::string(METADATA_KEY));
  if (found == metadata->end()) return std::nullopt;
  const Json &entry = found->second;
  if (!entry.is_object()) return std::nullopt;
  const Json *child = member(entry, "childID");
  const Json *structured = member(entry, "structured");
  if (!child || !child->is_string() || child->get<std::string>() != sessionID) return std::nullopt;
  if (!structured || !structured->is_boolean()) return std::nullopt;

  SessionMarker marker;
  marker.childID = sessionID;
  marker.structured = structured->get<bool>();
  if (const Json *kind = member(entry, "kind"); kind && kind->is_string()) {
    const std::string value = kind->get<std::string>();
    if (value == "agent" || value == "worker") marker.kind = value;
  }
  if (const Json *runID = member(entry, "runID"); runID && runID->is_string()) {
    marker.runID = runID->get<std::string>();
  }
  if (const Json *schema = member(entry, "schema"); schema && schema->is_object()) {
    marker.schema = *schema;
  }
  if (const Json *wrapped = member(entry, "wrapped"); wrapped && wrapped->is_boolean()) {
    marker.wrapped = wrapped->get<bool>();
  }
  if (const Json *closed = member(entry, "closed"); closed && closed->is_boolean()) {
    marker.closed = closed->get<bool>();
  }
  return marker;
}

void openWorker(const std::string &sessionID) { openWorkers().insert(sessionID); }

void releaseWorker(const std::string &sessionID) { openWorkers().erase(sessionID); }

bool isOpenWorker(const std::string &sessionID) { return openWorkers().contains(sessionID); }

std::set<std::string> openWorkerIDs() { return openWorkers(); }

bool isClosedWorker(const std::string &sessionID, const std::optional<Metadata> &metadata) {
  const auto marker = sessionMarker(sessionID, metadata);
  return marker && marker->closed == std::optional<bool>(true);
}

Metadata closedMetadata(const std::string &sessionID, const std::optional<Metadata> &metadata) {
  Metadata out = metadata ? *metadata : Metadata{};
  Json marker = Json::object();
  marker["childID"] = sessionID;
  marker["structured"] = false;
  marker["closed"] = true;
  out[std::string(METADATA_KEY)] = std::move(marker);
  return out;
}

bool isWorkerSession(const SessionRef &session) {
  const auto marker = sessionMarker(session.id, session.metadata);
  return session.parentID.has_value() && marker.has_value() &&
         marker->kind != std::optional<std::string>("agent");
}

void markStopping(const std::string &sessionID) { stoppingCounts()[sessionID] += 1; }

void unmarkStopping(const std::string &sessionID) {
  auto &counts = stoppingCounts();
  const auto found = counts.find(sessionID);
  if (found == counts.end() || found->second <= 1) {
    counts.erase(sessionID);
    return;
  }
  found->second -= 1;
}

bool isStopping(const std::string &sessionID) {
  const auto &counts = stoppingCounts();
  const auto found = counts.find(sessionID);
  return found != counts.end() && found->second > 0;
}

inst::List instructions(bool enabled, bool canSpawnAgents) {
  inst::Definition<std::string> definition{
      .key = std::string(INSTRUCTIONS_KEY),
      .read =
          [enabled, canSpawnAgents]() -> inst::ReadValue<std::string> {
        if (!enabled) return inst::removed;
        return std::string(canSpawnAgents ? guideText() : llmOnlyGuideText());
      },
      .initial = [](const std::string &text) { return text; },
      .changed =
          [](const std::string &previous, const std::string &current) -> std::optional<std::string> {
        if (current == llmOnlyGuideText() && previous.rfind("## agent()", 0) == 0) {
          return "agent() and agent.start() are no longer available in Code Mode scripts; llm() still is.\n\n" +
                 current;
        }
        return current;
      },
      .removed =
          [](const std::string &) -> std::optional<std::string> {
        return "agent(), agent.start() and llm() are no longer available in Code Mode scripts.";
      },
  };
  return inst::make(std::move(definition));
}

Json display(const std::string &name, const Json &args) {
  const Json *first = args.is_array() && !args.empty() ? &args[0] : nullptr;
  Json out = Json::object();
  if (name == "agent.start") {
    const Json *options = first && first->is_object() ? first : nullptr;
    if (options) {
      if (const Json *label = member(*options, "label"); label && label->is_string()) out["label"] = *label;
      if (const Json *agent = member(*options, "agent"); agent && agent->is_string()) out["agent"] = *agent;
      if (const Json *model = member(*options, "model"); model && model->is_string()) out["model"] = *model;
    }
    return out;
  }
  std::string prompt = first && first->is_string() ? first->get<std::string>() : std::string();
  if (::lazycode::util::jsLength(prompt) > 200) {
    prompt = ::lazycode::util::jsSlice(prompt, 0, 199) + "\xE2\x80\xA6";
  }
  out["prompt"] = prompt;
  const Json *options = args.is_array() && args.size() > 1 && args[1].is_object() ? &args[1] : nullptr;
  if (options) {
    if (const Json *label = member(*options, "label"); label && label->is_string()) out["label"] = *label;
    if (name == "agent") {
      if (const Json *agent = member(*options, "agent"); agent && agent->is_string()) out["agent"] = *agent;
    }
    if (const Json *model = member(*options, "model"); model && model->is_string()) out["model"] = *model;
    if (options->contains("schema")) out["schema"] = true;
  }
  return out;
}

}  // namespace lazycode::schema::codemode_agents

namespace lazycode::schema {
namespace ca = codemode_agents;

ca::CallError Codec<ca::CallError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("_tag") != ca::CallError::type) fields.fail("_tag", "expected CodeModeAgents.CallError");
  ca::CallError out;
  out.message = fields.required<std::string>("message");
  out.limit = fields.required<bool>("limit");
  return out;
}

Json Codec<ca::CallError>::encode(const ca::CallError &value) {
  Json out = Json::object();
  out["_tag"] = ca::CallError::type;
  out["message"] = value.message;
  out["limit"] = value.limit;
  return out;
}

}  // namespace lazycode::schema
