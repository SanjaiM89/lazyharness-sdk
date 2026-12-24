#include "ai/route/client.hpp"

#include <algorithm>
#include <cctype>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "ai/api_internal.hpp"
#include "ai/async_tools.hpp"
#include "ai/cache_policy.hpp"
#include "ai/cost.hpp"
#include "ai/effort_updates.hpp"
#include "ai/protocols/shared.hpp"
#include "ai/protocols/utils/tool_schema.hpp"
#include "ai/route/credential.hpp"
#include "ai/route/endpoint.hpp"
#include "ai/route/executor.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/tool_history.hpp"
#include "ai/tool_updates.hpp"
#include "ai/utils/json.hpp"
#include "ai/utils/sanitize.hpp"

namespace lazycode::ai::route::client {

namespace {

using namespace lazycode::ai;

template <class... Fs>
struct Overloaded : Fs... {
  using Fs::operator()...;
};
template <class... Fs>
Overloaded(Fs...) -> Overloaded<Fs...>;

template <class T>
struct IsVariant : std::false_type {};
template <class... Ts>
struct IsVariant<std::variant<Ts...>> : std::true_type {};

std::string cleanString(const std::string &value) { return utils::sanitizeSurrogates(value); }

Json cleanJson(const Json &value) { return utils::sanitizeSurrogates(value); }

std::map<std::string, std::string> cleanRecord(const std::map<std::string, std::string> &record) {
  std::map<std::string, std::string> out;
  for (const auto &[key, value] : record) out[cleanString(key)] = cleanString(value);
  return out;
}

// --- sanitizing the request ------------------------------------------------

schema::ToolEntry cleanTool(const schema::ToolEntry &entry);

media::Asset cleanAsset(const media::Asset &asset) {
  media::Asset::Input input;
  input.source = std::visit(
      Overloaded{
          [](media::BytesSource source) -> media::Source {
            source.mediaType = cleanString(source.mediaType);
            return source;
          },
          [](media::Base64Source source) -> media::Source {
            source.data = cleanString(source.data);
            source.mediaType = cleanString(source.mediaType);
            return source;
          },
          [](media::UrlSource source) -> media::Source {
            source.url = cleanString(source.url);
            if (source.mediaType) source.mediaType = cleanString(*source.mediaType);
            return source;
          },
          [](media::RefSource source) -> media::Source {
            source.provider = cleanString(source.provider);
            source.id = cleanString(source.id);
            if (source.mediaType) source.mediaType = cleanString(*source.mediaType);
            return source;
          },
      },
      asset.source);
  input.info = asset.info;
  if (input.info && input.info->encoding) input.info->encoding = cleanString(*input.info->encoding);
  if (input.info && input.info->format) input.info->format = cleanString(*input.info->format);
  input.native = asset.native;
  if (input.native) input.native = cleanJson(*input.native);
  return media::Asset(std::move(input));
}

schema::ToolResultValue cleanResult(schema::ToolResultValue value) {
  std::visit(
      Overloaded{
          [](schema::ToolResultJson &item) { item.value = cleanJson(item.value); },
          [](schema::ToolResultText &item) { item.value = cleanJson(item.value); },
          [](schema::ToolResultError &item) { item.value = cleanJson(item.value); },
          [](schema::ToolResultContent &item) {
            for (auto &content : item.value) {
              std::visit(
                  Overloaded{
                      [](lazycode::schema::tool::TextContent &text) { text.text = cleanString(text.text); },
                      [](lazycode::schema::tool::FileContent &file) {
                        file.uri = cleanString(file.uri);
                        file.mime = cleanString(file.mime);
                        if (file.name) file.name = cleanString(*file.name);
                      },
                  },
                  content);
            }
          },
      },
      value);
  return value;
}

schema::TextPart clean(schema::TextPart part) {
  part.text = cleanString(part.text);
  if (part.native) part.native = cleanJson(*part.native);
  return part;
}

schema::MediaPart clean(schema::MediaPart part) {
  if (part.filename) part.filename = cleanString(*part.filename);
  part.media = cleanAsset(part.media);
  if (part.native) part.native = cleanJson(*part.native);
  return part;
}

schema::ToolCallPart clean(schema::ToolCallPart part) {
  part.id = cleanString(part.id);
  part.name = cleanString(part.name);
  if (part.nameSpace) part.nameSpace = cleanString(*part.nameSpace);
  part.input = cleanJson(part.input);
  if (part.native) part.native = cleanJson(*part.native);
  return part;
}

schema::ToolResultPart clean(schema::ToolResultPart part) {
  part.id = cleanString(part.id);
  part.name = cleanString(part.name);
  if (part.nameSpace) part.nameSpace = cleanString(*part.nameSpace);
  part.result = cleanResult(part.result);
  if (part.native) part.native = cleanJson(*part.native);
  return part;
}

schema::ReasoningPart clean(schema::ReasoningPart part) {
  part.text = cleanString(part.text);
  if (part.encrypted) part.encrypted = cleanString(*part.encrypted);
  if (part.native) part.native = cleanJson(*part.native);
  return part;
}

schema::CompactionPart clean(schema::CompactionPart part) {
  std::visit(
      Overloaded{
          [](schema::EncryptedCompactionPart &item) {
            item.provider = cleanString(item.provider);
            if (item.id) item.id = cleanString(*item.id);
            item.encrypted = cleanString(item.encrypted);
          },
          [](schema::SummaryCompactionPart &item) {
            item.provider = cleanString(item.provider);
            if (item.id) item.id = cleanString(*item.id);
            if (item.text) item.text = cleanString(*item.text);
          },
      },
      part);
  return part;
}

schema::EffortPart clean(schema::EffortPart part) {
  if (part.effort) part.effort = cleanString(*part.effort);
  if (part.previous) part.previous = cleanString(*part.previous);
  return part;
}

schema::ToolDefinition clean(const schema::ToolDefinition &value) {
  return std::get<schema::ToolDefinition>(cleanTool(value));
}

std::shared_ptr<schema::ToolNamespace> clean(const std::shared_ptr<schema::ToolNamespace> &value) {
  return std::get<std::shared_ptr<schema::ToolNamespace>>(cleanTool(value));
}

template <class Part>
Part cleanPartValue(const Part &part) {
  if constexpr (IsVariant<Part>::value)
    return std::visit([](const auto &item) -> Part { return clean(item); }, part);
  else
    return clean(part);
}

template <class Part>
std::vector<Part> cleanParts(const std::vector<Part> &parts) {
  std::vector<Part> out;
  out.reserve(parts.size());
  for (const auto &part : parts) out.push_back(cleanPartValue(part));
  return out;
}

schema::ToolEntry cleanTool(const schema::ToolEntry &entry) {
  if (const auto *definition = std::get_if<schema::ToolDefinition>(&entry)) {
    schema::ToolDefinition next = *definition;
    next.name = cleanString(next.name);
    next.description = cleanString(next.description);
    next.inputSchema = cleanJson(next.inputSchema);
    if (next.outputSchema) next.outputSchema = cleanJson(*next.outputSchema);
    if (next.freeform) {
      std::visit(Overloaded{
                     [](lazycode::schema::tool::FreeformText &value) {
                       if (value.field) value.field = cleanString(*value.field);
                     },
                     [](lazycode::schema::tool::FreeformRegex &value) {
                       value.pattern = cleanString(value.pattern);
                       if (value.field) value.field = cleanString(*value.field);
                     },
                     [](lazycode::schema::tool::FreeformLark &value) {
                       value.grammar = cleanString(value.grammar);
                       if (value.field) value.field = cleanString(*value.field);
                     },
                 },
                 *next.freeform);
    }
    if (next.native) next.native = cleanJson(*next.native);
    return next;
  }
  auto space = std::make_shared<schema::ToolNamespace>(*std::get<std::shared_ptr<schema::ToolNamespace>>(entry));
  space->name = cleanString(space->name);
  if (space->description) space->description = cleanString(*space->description);
  space->tools = cleanParts(space->tools);
  return space;
}

schema::ToolChanges cleanToolChanges(const schema::ToolChanges &changes) {
  schema::ToolChanges out;
  for (const auto &tool : changes.add) out.add.push_back(cleanTool(tool));
  for (const auto &name : changes.remove) out.remove.push_back(cleanString(name));
  return out;
}

schema::Message cleanMessage(const schema::Message &message) {
  return std::visit(
      Overloaded{
          [](schema::SystemMessage item) -> schema::Message {
            if (item.id) item.id = cleanString(*item.id);
            item.content = cleanParts(item.content);
            if (item.tools) item.tools = cleanToolChanges(*item.tools);
            return item;
          },
          [](schema::UserMessage item) -> schema::Message {
            if (item.id) item.id = cleanString(*item.id);
            item.content = cleanParts(item.content);
            if (item.native) item.native = cleanJson(*item.native);
            return item;
          },
          [](schema::AssistantMessage item) -> schema::Message {
            if (item.id) item.id = cleanString(*item.id);
            item.content = cleanParts(item.content);
            if (item.native) item.native = cleanJson(*item.native);
            return item;
          },
          [](schema::ToolMessage item) -> schema::Message {
            if (item.id) item.id = cleanString(*item.id);
            item.content = cleanParts(item.content);
            return item;
          },
      },
      message);
}

// The request without `model`, like upstream: every string and key is made
// well-formed. The port keeps typed structs, so no class restoration follows.
Request sanitizeRequest(const Request &request) {
  Request out = request;
  if (out.native) out.native = cleanJson(*out.native);
  if (out.apiKey) out.apiKey = cleanString(*out.apiKey);
  if (out.http) {
    if (out.http->headers) out.http->headers = cleanRecord(*out.http->headers);
    if (out.http->query) out.http->query = cleanRecord(*out.http->query);
    if (out.http->body) out.http->body = cleanJson(*out.http->body);
    if (out.http->tls) {
      out.http->tls->cert = cleanString(out.http->tls->cert);
      out.http->tls->key = cleanString(out.http->tls->key);
      if (out.http->tls->passphrase) out.http->tls->passphrase = cleanString(*out.http->tls->passphrase);
    }
  }
  if (out.stop)
    for (auto &value : *out.stop) value = cleanString(value);
  for (auto &part : out.system) {
    part.text = cleanString(part.text);
    if (!part.metadata) continue;
    std::map<std::string, Json> metadata;
    for (const auto &[key, value] : *part.metadata) metadata[cleanString(key)] = cleanJson(value);
    part.metadata = std::move(metadata);
  }
  for (auto &message : out.messages) message = cleanMessage(message);
  for (auto &tool : out.tools) tool = cleanTool(tool);
  if (out.toolChoice && out.toolChoice->name) out.toolChoice->name = cleanString(*out.toolChoice->name);
  if (out.cache) {
    if (auto *object = std::get_if<schema::CachePolicyObject>(&*out.cache)) {
      if (object->ttl) object->ttl = cleanString(*object->ttl);
      if (object->messages) object->messages = cleanJson(*object->messages);
    } else {
      *out.cache = cleanString(std::get<std::string>(*out.cache));
    }
  }
  if (out.affinity) out.affinity = cleanString(*out.affinity);
  return out;
}

// --- preparation -----------------------------------------------------------

std::vector<schema::ToolEntry> dedupeTools(const std::vector<schema::ToolEntry> &tools) {
  std::vector<schema::ToolEntry> out;
  std::map<std::string, size_t> position;
  for (const auto &tool : tools) {
    const std::string key = std::string(schema::tag(tool)) + ":" + nameOf(tool);
    const auto found = position.find(key);
    if (found == position.end()) {
      position[key] = out.size();
      out.push_back(tool);
    } else {
      out[found->second] = tool;
    }
  }
  for (auto &tool : out) {
    auto *space = std::get_if<std::shared_ptr<schema::ToolNamespace>>(&tool);
    if (space == nullptr) continue;
    auto next = std::make_shared<schema::ToolNamespace>(**space);
    next->tools = dedupeTools((*space)->tools);
    tool = std::move(next);
  }
  return out;
}

endpoint::Resolved<Json, Request> endpoint(const api::LanguageApi &value) {
  endpoint::Resolved<Json, Request> out;
  out.path = value.wire ? value.wire->path
                        : endpoint::EndpointPart<Json, Request>(std::string());
  if (value.host.baseURL) {
    if (const auto *fixed = std::get_if<std::string>(&*value.host.baseURL)) out.baseURL = *fixed;
  }
  if (value.query)
    for (const auto &[key, text] : *value.query) out.query[key] = text;
  return out;
}

lazycode::Result<transport::HttpPrepared<std::string>, schema::AIError> prepareTransport(
    const api::LanguageApi &value, const Json &body, const Request &request, const ExecuteOptions &options) {
  transport::TransportPrepareInput input;
  input.body = body;
  input.request = request;
  input.endpoint = endpoint(value);
  std::optional<ApiKeyInput> key;
  if (request.apiKey) key = ApiKeyInput(*request.apiKey);
  input.auth = credential::resolve(value.auth, request.model.auth, key);
  input.encodeBody = utils::json::encodeJson;
  input.headers = value.wire->headers;
  input.middleware = options.http;
  input.webSocket = options.webSocket;
  return value.wire->transport.prepare(input);
}

std::optional<schema::AIError> requireBaseURL(const Request &request) {
  if (request.model.language && request.model.language->api.host.baseURL) return std::nullopt;
  schema::InvalidRequest reason;
  reason.message = label(request.model) + " needs a baseURL";
  return schema::AIError{reason, std::nullopt};
}

bool isFileReference(const std::string &value) {
  size_t index = 0;
  while (index < value.size() && std::isspace(static_cast<unsigned char>(value[index]))) index += 1;
  const std::string prefix = "file:";
  if (value.size() - index < prefix.size()) return false;
  for (size_t offset = 0; offset < prefix.size(); ++offset)
    if (std::tolower(static_cast<unsigned char>(value[index + offset])) != prefix[offset]) return false;
  return true;
}

std::vector<std::string> references(const Request &request) {
  std::vector<std::string> out;
  for (const auto &message : request.messages) {
    std::visit(
        [&](const auto &msg) {
          for (const auto &part : msg.content) {
            auto handle = Overloaded{
                [&](const schema::MediaPart &mediaPart) {
                  std::visit(Overloaded{
                                 [&](const media::UrlSource &source) { out.push_back(source.url); },
                                 [&](const media::RefSource &source) { out.push_back(source.id); },
                                 [](const auto &) {},
                             },
                             mediaPart.media.source);
                },
                [&](const schema::ToolResultPart &result) {
                  if (const auto *content = std::get_if<schema::ToolResultContent>(&result.result))
                    for (const auto &item : content->value)
                      if (const auto *file = std::get_if<lazycode::schema::tool::FileContent>(&item))
                        out.push_back(file->uri);
                },
                [](const auto &) {},
            };
            if constexpr (IsVariant<std::decay_t<decltype(part)>>::value)
              std::visit(handle, part);
            else
              handle(part);
          }
        },
        message);
  }
  return out;
}

std::set<std::string> forceableNames(const Request &request) {
  std::vector<std::string> names;
  std::function<void(const std::vector<schema::ToolEntry> &, const std::vector<std::string> &)> collect =
      [&](const std::vector<schema::ToolEntry> &tools, const std::vector<std::string> &path) {
        for (const auto &tool : tools) {
          if (const auto *space = std::get_if<std::shared_ptr<schema::ToolNamespace>>(&tool)) {
            auto next = path;
            next.push_back((*space)->name);
            collect((*space)->tools, next);
            continue;
          }
          auto joined = path;
          joined.push_back(std::get<schema::ToolDefinition>(tool).name);
          std::string dotted;
          std::string underscored;
          for (size_t index = 0; index < joined.size(); ++index) {
            if (index != 0) {
              dotted += ".";
              underscored += "_";
            }
            dotted += joined[index];
            underscored += joined[index];
          }
          names.push_back(std::move(dotted));
          names.push_back(std::move(underscored));
        }
      };
  std::vector<schema::ToolEntry> tools = request.tools;
  for (const auto &message : request.messages) {
    const auto *system = std::get_if<schema::SystemMessage>(&message);
    if (system == nullptr || !system->tools) continue;
    tools.insert(tools.end(), system->tools->add.begin(), system->tools->add.end());
  }
  collect(tools, {});
  return std::set<std::string>(names.begin(), names.end());
}

Json encodeCustomRequest(const Request &request) {
  Json body = Json::object();
  Json modelRecord = Json::object();
  modelRecord["id"] = request.model.id;
  modelRecord["provider"] = request.model.provider;
  if (request.model.language) modelRecord["api"] = request.model.language->api.name;
  body["model"] = std::move(modelRecord);
  if (!request.system.empty()) {
    Json system = Json::array();
    for (const auto &part : request.system) system.push_back(lazycode::schema::encodeValue(part));
    body["system"] = std::move(system);
  }
  Json messages = Json::array();
  for (const auto &message : request.messages) messages.push_back(lazycode::schema::encodeValue(message));
  body["messages"] = std::move(messages);
  if (!request.tools.empty()) {
    Json tools = Json::array();
    for (const auto &entry : request.tools) tools.push_back(lazycode::schema::encodeValue(entry));
    body["tools"] = std::move(tools);
  }
  if (request.toolChoice) body["toolChoice"] = lazycode::schema::encodeValue(*request.toolChoice);
  if (request.maxTokens) body["maxTokens"] = *request.maxTokens;
  if (request.temperature) body["temperature"] = *request.temperature;
  if (request.topP) body["topP"] = *request.topP;
  if (request.topK) body["topK"] = *request.topK;
  if (request.frequencyPenalty) body["frequencyPenalty"] = *request.frequencyPenalty;
  if (request.presencePenalty) body["presencePenalty"] = *request.presencePenalty;
  if (request.seed) body["seed"] = *request.seed;
  if (request.stop) body["stop"] = *request.stop;
  if (request.native) body["native"] = *request.native;
  if (request.affinity) body["affinity"] = *request.affinity;
  if (request.includeRaw) body["includeRaw"] = true;
  if (request.apiKey) body["apiKey"] = *request.apiKey;
  return body;
}

}  // namespace

std::string label(const model::Model &model) {
  if (!model.language) return model.provider;
  return model.provider + "/" + model.language->api.name;
}

Request resolveRequestOptions(const Request &request) {
  Request normalized = async_tools::applyAsyncTools(request);
  auto messages = tool_history::normalizeToolHistory(normalized.messages);
  if (!(messages == normalized.messages)) normalized.messages = std::move(messages);

  const auto options = normalized.model.language ? normalized.model.language->options : std::nullopt;
  const auto capabilities = normalized.model.language ? normalized.model.language->capabilities : std::nullopt;

  std::vector<std::optional<schema::HttpOptions>> transport;
  if (options && options->http) transport.push_back(schema::HttpOptions(*options->http));
  else transport.push_back(std::nullopt);
  if (normalized.http) transport.push_back(schema::HttpOptions(*normalized.http));
  else transport.push_back(std::nullopt);
  const auto http = schema::mergeTransport(transport).http;

  std::vector<std::optional<schema::GenerationOptionsFields>> generation;
  if (options) generation.push_back(static_cast<const schema::GenerationOptionsFields &>(*options));
  generation.push_back(static_cast<const schema::GenerationOptionsFields &>(normalized));
  const auto merged = schema::mergeGeneration(generation);

  Request out = normalized;
  static_cast<schema::GenerationOptionsFields &>(out) = merged;
  // Models that reject a sampling knob fail the whole request, so drop the
  // ones the catalog marks unsupported.
  if (capabilities && capabilities->temperature == false) out.temperature = std::nullopt;
  if (capabilities && capabilities->topP == false) out.topP = std::nullopt;
  if (capabilities && capabilities->topK == false) out.topK = std::nullopt;
  out.native = schema::mergeNativeOptions({options ? options->native : std::nullopt, normalized.native});
  out.http = http ? std::optional<schema::RequestHttpOptions>(schema::RequestHttpOptions(*http)) : std::nullopt;
  return out;
}

Request prepareRequest(const Request &request) {
  const Request sanitized = sanitizeRequest(resolveRequestOptions(request));
  const auto project = [&](const std::vector<schema::ToolEntry> &tools) {
    return protocols::utils::tool_schema_projection::tools(dedupeTools(tools), sanitized.model);
  };

  Request updated = planToolUpdates(sanitized);
  updated.tools = project(updated.tools);
  updated = mapToolUpdates(updated, project);
  updated = cache_policy::applyCachePolicy(effort_updates::applyEffortUpdates(updated));

  const auto wire = api_internal::httpApi(updated.model);
  if (wire && wire->headers) {
    auto headers = (*wire->headers)(updated);
    schema::RequestHttpOptions http = updated.http.value_or(schema::RequestHttpOptions{});
    std::map<std::string, std::string> merged = std::move(headers);
    if (http.headers)
      for (const auto &[key, value] : *http.headers) merged[key] = value;
    http.headers = std::move(merged);
    updated.http = std::move(http);
  }
  return updated;
}

asio::awaitable<lazycode::Result<Compiled, schema::AIError>> compile(const Request &request,
                                                                    const ExecuteOptions &options) {
  using Outcome = lazycode::Result<Compiled, schema::AIError>;
  for (const auto &reference : references(request)) {
    if (!isFileReference(reference)) continue;
    schema::InvalidRequest reason;
    reason.message = "Local file references must be read with ai.file(path) before sending";
    co_return Outcome::err(schema::AIError{reason, std::nullopt});
  }
  if (request.toolChoice && request.toolChoice->type == "tool" && request.toolChoice->name) {
    const auto &forced = *request.toolChoice->name;
    if (forceableNames(request).count(forced) == 0) {
      schema::InvalidRequest reason;
      reason.message = "Tool choice names \"" + forced + "\", which is not one of the request's tools";
      co_return Outcome::err(schema::AIError{reason, std::nullopt});
    }
  }

  api::LanguageApi api;
  if (request.model.language) api = api_internal::internal(request.model.language->api);
  Compiled compiled;
  compiled.api = api;
  if (api_internal::isCustom(api)) {
    compiled.request = prepareRequest(request);
    co_return Outcome::ok(std::move(compiled));
  }
  if (const auto base = requireBaseURL(request)) co_return Outcome::err(*base);

  compiled.request = prepareRequest(request);
  auto built = co_await api.wire->protocol.body.from(compiled.request);
  if (!built) co_return Outcome::err(built.error());
  Json body = protocol::withNative(api.wire->protocol, compiled.request, std::move(built).value());
  auto prepared = prepareTransport(api, body, compiled.request, options);
  if (!prepared) co_return Outcome::err(prepared.error());
  compiled.body = std::move(body);
  compiled.prepared = std::move(prepared).value();
  co_return Outcome::ok(std::move(compiled));
}

asio::awaitable<lazycode::Result<CompiledRequest, schema::AIError>> compileRequest(const Request &request) {
  using Outcome = lazycode::Result<CompiledRequest, schema::AIError>;
  auto compiled = co_await compile(request);
  if (!compiled) co_return Outcome::err(compiled.error());
  const bool custom = api_internal::isCustom(compiled.value().api);
  CompiledRequest out;
  out.api = compiled.value().api.name;
  out.protocol = custom ? compiled.value().api.name : compiled.value().api.wire->protocol.id;
  out.model = compiled.value().request.model;
  out.body = custom ? std::optional<Json>(encodeCustomRequest(compiled.value().request))
                    : compiled.value().body;
  out.transport = custom ? compiled.value().api.name : compiled.value().api.wire->transport.id;
  co_return Outcome::ok(std::move(out));
}

namespace {

schema::AIError attachHttp(schema::AIError error, const std::optional<schema::HttpContext> &http) {
  if (!http || schema::http(error.reason)) return error;
  error.reason = schema::withContext(error.reason, std::nullopt, http);
  return error;
}

// JSON text frames are parsed; non-JSON sentinels such as `[DONE]` stay strings.
Json rawFrame(const std::string &frame) {
  try {
    return utils::json::decodeJson(frame);
  } catch (...) {
    return Json(frame);
  }
}

schema::AIError applyFrameError(const schema::AIError &error, const std::string &frame, const Json &event,
                                const transport::TransportExecution<std::string> &execution) {
  const std::optional<std::string> current = schema::fields(error.reason).body;
  const std::string encoded = utils::json::encodeJson(event);
  std::string body;
  if (current && *current != encoded) {
    body = *current;
  } else if (execution.body) {
    if (auto mapped = execution.body(frame)) body = std::move(*mapped);
    else body = frame;
  } else {
    body = frame;
  }
  schema::AIError out = error;
  out.reason = schema::withContext(error.reason, std::move(body), std::nullopt);
  return out;
}

EventStream requireTerminalEventStream(const std::string &route, EventStream source,
                                       std::optional<schema::HttpContext> http) {
  struct State {
    std::string route;
    EventStream source;
    std::optional<schema::HttpContext> http;
    bool finishSeen = false;
  };
  auto state = std::make_shared<State>(State{route, std::move(source), std::move(http)});
  return EventStream([state]() -> asio::awaitable<EventStream::Item> {
    auto item = co_await state->source.next();
    if (!item) co_return EventStream::Item::err(attachHttp(std::move(item).error(), state->http));
    if (!item->has_value()) {
      if (state->finishSeen) co_return EventStream::Item::ok(std::nullopt);
      co_return EventStream::Item::err(attachHttp(executor::incompleteStreamError(), state->http));
    }
    schema::StreamEvent event = std::move(**item);
    const std::string_view type = schema::tag(event);
    if (state->finishSeen && type != "raw") {
      auto error = protocols::shared::eventError(
          state->route, "Provider emitted " + std::string(type) + " after the terminal event");
      co_return EventStream::Item::err(attachHttp(std::move(error), state->http));
    }
    if (type == "finish") state->finishSeen = true;
    co_return EventStream::Item::ok(std::move(event));
  });
}

schema::StreamEvent priceEvent(schema::StreamEvent event, const schema::Cost &cost, const Json &body,
                               const std::optional<schema::CacheTTL> &cacheTTL) {
  const auto priceUsage = [&](std::optional<schema::Usage> &usage) {
    if (!usage || usage->cost) return;
    const auto facts = ai::cost::costFacts(*usage, body, std::chrono::system_clock::now(), cacheTTL);
    const double usd = ai::cost::estimateCost(cost, *usage, facts);
    usage->cost = schema::Usage::Cost{usd, schema::Usage::Cost::Source::estimate};
  };
  if (auto *step = std::get_if<schema::StepFinish>(&event)) {
    priceUsage(step->usage);
  } else if (auto *finish = std::get_if<schema::Finish>(&event)) {
    priceUsage(finish->usage);
  }
  return event;
}

}  // namespace

EventStream streamPrepared(const api::LanguageApi &api,
                           const std::optional<transport::HttpPrepared<std::string>> &prepared,
                           const Request &request, const transport::TransportRuntime &runtime,
                           const ExecuteOptions &options) {
  struct Run {
    api::LanguageApi api;
    std::optional<transport::HttpPrepared<std::string>> prepared;
    Request request;
    transport::TransportRuntime runtime;
    ExecuteOptions options;
    bool started = false;
    bool done = false;
    std::optional<transport::TransportExecution<std::string>> execution;
    Json protocolState = Json::object();
    bool finishSeen = false;
    bool framesEnded = false;
    bool haltDone = false;
    bool completeDone = false;
    std::deque<schema::StreamEvent> pending;
  };
  auto run = std::make_shared<Run>(Run{api, prepared, request, runtime, options});
  return EventStream([run]() -> asio::awaitable<EventStream::Item> {
    using Item = EventStream::Item;
    if (run->done) co_return Item::ok(std::nullopt);
    if (!run->started) {
      run->started = true;
      if (!run->api.wire || !run->prepared) {
        co_return Item::err(protocols::shared::invalidRequest(label(run->request.model) + " has no prepared request"));
      }
      transport::TransportExecuteOptions executeOptions;
      executeOptions.webSocket = run->options.webSocket;
      auto executed = co_await run->api.wire->transport.execute(*run->prepared, run->request, run->runtime,
                                                                executeOptions);
      if (!executed) co_return Item::err(std::move(executed).error());
      run->execution = std::move(executed).value();
      const auto &protocol = run->api.wire->protocol;
      run->protocolState = protocol.stream.initial ? protocol.stream.initial(run->request) : Json::object();
    }

    const auto &protocol = run->api.wire->protocol;
    auto &execution = *run->execution;
    const std::string route = label(run->request.model);
    while (true) {
      if (!run->pending.empty()) {
        schema::StreamEvent event = std::move(run->pending.front());
        run->pending.pop_front();
        const std::string_view type = schema::tag(event);
        if (run->finishSeen && type != "raw") {
          // Raw events carry provider frames that may trail the terminal event.
          auto error = protocols::shared::eventError(
              route, "Provider emitted " + std::string(type) + " after the terminal event");
          co_return Item::err(attachHttp(std::move(error), execution.http));
        }
        if (type == "finish") run->finishSeen = true;
        co_return Item::ok(std::move(event));
      }

      if (run->framesEnded) {
        if (!run->haltDone) {
          run->haltDone = true;
          if (protocol.stream.onHalt) {
            auto halted = co_await protocol.stream.onHalt(run->protocolState);
            if (!halted) co_return Item::err(attachHttp(std::move(halted).error(), execution.http));
            for (auto &event : halted.value()) run->pending.push_back(std::move(event));
            continue;
          }
          continue;
        }
        if (!run->finishSeen) {
          co_return Item::err(attachHttp(executor::incompleteStreamError(), execution.http));
        }
        if (execution.complete && !run->completeDone) {
          run->completeDone = true;
          co_await (*execution.complete)();
        }
        run->done = true;
        co_return Item::ok(std::nullopt);
      }

      auto item = co_await execution.frames.next();
      if (!item) co_return Item::err(attachHttp(std::move(item).error(), execution.http));
      if (!item->has_value()) {
        run->framesEnded = true;
        continue;
      }
      std::string frame = std::move(**item);
      if (!protocol.stream.event) {
        co_return Item::err(attachHttp(
            protocols::shared::eventError(run->api.name, "Invalid " + route + " stream event", frame),
            execution.http));
      }
      auto decoded = protocol.stream.event(frame);
      if (!decoded) {
        auto error = protocols::shared::eventError(run->api.name, "Invalid " + route + " stream event", frame);
        error = applyFrameError(error, frame, Json(frame), execution);
        co_return Item::err(attachHttp(std::move(error), execution.http));
      }
      Json event = std::move(decoded).value();
      const bool terminal = protocol.stream.terminal && protocol.stream.terminal(event);
      auto stepped = co_await protocol.stream.step(run->protocolState, event);
      if (!stepped) {
        auto error = applyFrameError(stepped.error(), frame, event, execution);
        co_return Item::err(attachHttp(std::move(error), execution.http));
      }
      auto &stepResult = stepped.value();
      run->protocolState = std::move(stepResult.first);
      if (run->request.includeRaw) {
        Json raw = execution.raw ? execution.raw(frame) : rawFrame(frame);
        run->pending.push_back(schema::stream_event::raw(schema::RawEvent{std::move(raw)}));
      }
      for (auto &eventOut : stepResult.second) run->pending.push_back(std::move(eventOut));
      if (terminal) run->framesEnded = true;
    }
  });
}

EventStream streamRequestWith(const transport::TransportRuntime &runtime, const Request &request,
                              const StreamOptions &options) {
  struct Run {
    Request request;
    StreamOptions options;
    transport::TransportRuntime runtime;
    bool started = false;
    bool done = false;
    EventStream inner;
    std::optional<schema::Cost> cost;
    Json body;
    std::optional<schema::CacheTTL> cacheTTL;
  };
  auto run = std::make_shared<Run>(Run{request, options, runtime});
  return EventStream([run]() -> asio::awaitable<EventStream::Item> {
    using Item = EventStream::Item;
    if (run->done) co_return Item::ok(std::nullopt);
    if (!run->started) {
      run->started = true;
      ExecuteOptions executeOptions;
      executeOptions.http = run->options.http;
      auto compiledResult = co_await compile(run->request, executeOptions);
      if (!compiledResult) co_return Item::err(std::move(compiledResult).error());
      Compiled compiled = std::move(compiledResult).value();
      const std::string route = label(compiled.request.model);
      EventStream stream;
      if (api_internal::isCustom(compiled.api)) {
        if (!compiled.api.run) {
          co_return Item::err(protocols::shared::invalidRequest(
              "Custom API " + compiled.api.name + " has no stream function"));
        }
        stream = requireTerminalEventStream(
            route, compiled.api.run->run(compiled.request, run->runtime, executeOptions), std::nullopt);
      } else {
        stream = streamPrepared(compiled.api, compiled.prepared, compiled.request, run->runtime, executeOptions);
      }
      if (compiled.request.model.language && compiled.request.model.language->cost) {
        run->cost = compiled.request.model.language->cost;
        run->body = compiled.body.value_or(Json());
        run->cacheTTL = cache_policy::requestTTL(compiled.request);
      }
      run->inner = std::move(stream);
    }
    auto item = co_await run->inner.next();
    if (!item) co_return Item::err(std::move(item).error());
    if (!item->has_value()) {
      run->done = true;
      co_return Item::ok(std::nullopt);
    }
    schema::StreamEvent event = std::move(**item);
    if (run->cost) event = priceEvent(std::move(event), *run->cost, run->body, run->cacheTTL);
    co_return Item::ok(std::move(event));
  });
}

asio::awaitable<lazycode::Result<schema::TextResponse, schema::AIError>> generateWith(
    std::function<EventStream(const Request &, const StreamOptions &)> stream, Request request,
    StreamOptions options) {
  using Outcome = lazycode::Result<schema::TextResponse, schema::AIError>;
  schema::ResponseState state = schema::ResponseFold::empty();
  EventStream source = stream(request, options);
  while (true) {
    auto item = co_await source.next();
    if (!item) {
      co_return Outcome::err(
          schema::withPartial(std::move(item).error(), schema::ResponseFold::partial(state)));
    }
    if (!item->has_value()) break;
    schema::ResponseFold::reduce(state, **item);
  }
  if (auto response = schema::ResponseFold::complete(state)) {
    co_return Outcome::ok(std::move(*response));
  }
  co_return Outcome::err(
      schema::withPartial(executor::incompleteStreamError(), schema::ResponseFold::partial(state)));
}

TextOperations textOperations(const executor::Interface &executor) {
  TextOperations ops;
  ops.stream = [executor](const Request &request, const StreamOptions &options) {
    return streamRequestWith(transport::TransportRuntime{executor}, request, options);
  };
  ops.generate = [stream = ops.stream](const Request &request, const StreamOptions &options) {
    return generateWith(stream, request, options);
  };
  return ops;
}

}  // namespace lazycode::ai::route::client
