#include "ai/route/client.hpp"

#include <algorithm>
#include <cctype>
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
#include "ai/effort_updates.hpp"
#include "ai/protocols/shared.hpp"
#include "ai/protocols/utils/tool_schema.hpp"
#include "ai/route/credential.hpp"
#include "ai/route/endpoint.hpp"
#include "ai/route/wire.hpp"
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
  out.body = compiled.value().body;
  out.transport = custom ? compiled.value().api.name : compiled.value().api.wire->transport.id;
  co_return Outcome::ok(std::move(out));
}

}  // namespace lazycode::ai::route::client
