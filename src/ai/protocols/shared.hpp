#pragma once

#include <cstddef>
#include <exception>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ai/media.hpp"
#include "ai/model.hpp"
#include "ai/route/request.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "ai/utils/json.hpp"
#include "ai/utils/record.hpp"
#include "util/result.hpp"

namespace lazycode::ai::protocols::shared {

using Json = lazycode::schema::Json;

inline constexpr size_t OPENAI_PROMPT_CACHE_KEY_MAX_LENGTH = 64;

// One streamed tool call's identity and raw JSON argument text so far.
struct ToolAccumulator {
  std::string id;
  std::string name;
  std::optional<std::string> nameSpace;
  std::string input;
};

// --- token math -------------------------------------------------------------

// A provider-supplied total wins; otherwise input + output when either is
// known, and nullopt when neither is.
std::optional<double> totalTokens(std::optional<double> inputTokens, std::optional<double> outputTokens,
                                  std::optional<double> total);

// total - subtrahend, clamped to zero. nullopt total stays nullopt; nullopt
// subtrahend returns the total unchanged.
std::optional<double> subtractTokens(std::optional<double> total, std::optional<double> subtrahend);

// Sum of optional counts, nullopt only when every value is nullopt.
std::optional<double> sumTokens(const std::vector<std::optional<double>> &values);

// Caps an explicit thinking budget at half the output limit; smaller budgets,
// special values and requests without an output limit pass through.
double fitThinkingBudget(double budget, std::optional<double> maxTokens, double minimum = 1);

struct TokenMeter {
  std::optional<double> tokens;
};

struct TokenFlow {
  std::optional<TokenMeter> input;
  std::optional<TokenMeter> output;

  bool operator==(const TokenFlow &) const = default;
};

// A missing or zero count gets no meter.
std::optional<TokenFlow> tokenFlow(std::optional<double> input, std::optional<double> output);

struct ModalityTokens {
  std::string modality;
  std::optional<double> tokens;
};

struct ModalityUsage {
  std::optional<TokenFlow> image;
  std::optional<TokenFlow> audio;
  std::optional<TokenFlow> video;
};

ModalityUsage modalityUsage(const std::vector<ModalityTokens> &input, const std::vector<ModalityTokens> &output);

// --- text helpers -----------------------------------------------------------

// Join the text of a list of parts with newlines.
std::string joinText(const std::vector<std::string> &texts);

// Stable fallback representation for chronological system updates on routes
// without that privileged role: visible, lower-authority user text.
std::string wrapSystemUpdate(const std::vector<std::string> &texts);

// A text-only system update, already wrapped for a route without the native
// role; the last part's cache hint is kept. A message with a non-text part is
// an UnsupportedContent error.
lazycode::Result<schema::TextPart, schema::AIError> wrappedSystemUpdate(const std::string &route,
                                                                      const schema::Message &message);

// A codec decode step whose failure becomes an InvalidRequest AIError.
template <class T>
lazycode::Result<T, schema::AIError> validateWith(const Json &payload) {
  auto decoded = lazycode::schema::decode<T>(payload);
  if (decoded) return lazycode::Result<T, schema::AIError>::ok(std::move(decoded).value());
  return lazycode::Result<T, schema::AIError>::err(invalidRequest(decoded.error().message()));
}

// --- prompt cache affinity --------------------------------------------------

// Whether the model accepts request affinity in the body; nullopt leaves it
// to the protocol's default.
std::optional<bool> acceptsAffinity(const model::Model &model);

// Body-level `prompt_cache_key` is off when caching is disabled or the model
// explicitly rejects the field. Header-based affinity is unaffected.
bool sendsPromptCacheKey(const route::Request &request);

// The affinity clamped to the providers' 64-code-point key limit, or nullopt
// when it is not sent.
std::optional<std::string> promptCacheKey(const route::Request &request);

// --- media ------------------------------------------------------------------

// The remote URL of a `url` asset, for protocols that accept http(s)
// references natively.
std::optional<std::string> mediaUrl(const media::Asset &asset);

struct MediaReference {
  // "dataUrl", "url" or "ref"
  std::string type;
  std::string value;

  bool operator==(const MediaReference &) const = default;
};

// The one string a provider can address an asset by: inline payloads as a
// data URL, url sources as their URL, and this provider's own ref as its id.
lazycode::Result<MediaReference, schema::AIError> mediaReference(const media::Asset &asset,
                                                                 const std::optional<schema::ProviderID> &provider,
                                                                 const std::string &label);

schema::AIError inlineRequired(const std::string &route, const media::Asset &asset);

// Inline view or a typed InvalidRequest.
lazycode::Result<media::Inline, schema::AIError> requireInlineMedia(const std::string &route,
                                                                    const media::Asset &asset);

// Lift a tool-result file into a MediaPart; the declared mime wins.
schema::MediaPart toolFileMedia(const lazycode::schema::tool::FileContent &item);

// --- tool results -----------------------------------------------------------

std::string toolResultText(const schema::ToolResultPart &part);

// --- errors -----------------------------------------------------------------

std::string errorText(const std::exception_ptr &error);
std::string errorText(const Json &error);

// The canonical invalid-request constructor shared by protocol lowering.
schema::AIError invalidRequest(const std::string &message,
                               std::optional<schema::Defect> cause = std::nullopt);

// For an operation the selected route does not implement.
schema::AIError unsupportedOperation(const std::string &operation, const std::string &message,
                                     std::optional<schema::ProviderID> provider = std::nullopt,
                                     std::optional<std::string> route = std::nullopt);

// An InvalidOutput for a frame that did not decode.
schema::AIError eventError(const std::string &route, const std::string &message,
                           std::optional<std::string> body = std::nullopt);

lazycode::Result<Json, schema::AIError> parseJson(const std::string &route, const std::string &input,
                                                  const std::string &message);

// Parse streamed tool input; an empty string is "{}".
lazycode::Result<Json, schema::AIError> parseToolInput(const std::string &route, const std::string &name,
                                                       const std::string &raw);

// --- tool choice ------------------------------------------------------------

// Run the case matching the choice; every case returns the same type.
template <class T>
T matchToolChoice(const schema::ToolChoice &choice, const std::function<T()> &autoCase,
                  const std::function<T()> &noneCase, const std::function<T()> &requiredCase,
                  const std::function<T(const std::string &)> &toolCase) {
  if (choice.type == "auto") return autoCase();
  if (choice.type == "none") return noneCase();
  if (choice.type == "required") return requiredCase();
  return toolCase(choice.name.value_or(""));
}

// The request fields flattening changes.
struct FlattenedRequest {
  std::vector<schema::ToolEntry> tools;
  std::vector<schema::Message> messages;
  std::optional<schema::ToolChoice> toolChoice;
};

// The request as a protocol without native namespaces sees it: tools, tool
// updates, past calls and a forced choice all use flattened names.
FlattenedRequest flattenRequestFields(const std::vector<schema::ToolEntry> &tools,
                                      const std::vector<schema::Message> &messages,
                                      const std::optional<schema::ToolChoice> &toolChoice);

template <class Model>
schema::LLMRequest<Model> flattenRequest(schema::LLMRequest<Model> request) {
  FlattenedRequest flattened = flattenRequestFields(request.tools, request.messages, request.toolChoice);
  request.tools = std::move(flattened.tools);
  request.messages = std::move(flattened.messages);
  request.toolChoice = std::move(flattened.toolChoice);
  return request;
}

// Whether a content part's type is one of `types`.
bool supportsContent(const schema::ContentPart &part, const std::vector<std::string> &types);

std::string formatContentTypes(const std::vector<std::string> &types);

schema::AIError unsupportedContent(const std::string &route, const std::string &role,
                                   const std::vector<std::string> &types);

// --- billing ----------------------------------------------------------------

// USD a host reported it charged, as Usage.cost.
schema::Usage::Cost charged(double usd);

// Billing an endpoint reports beside its token usage.
std::optional<schema::Usage::Cost> reportedBilling(const Json &usage, const std::vector<Json> &frames);

// The USD an xAI media endpoint reported in its raw usage.
std::optional<schema::Usage> xaiUsage(const Json &usage);

// The filter that blocked a response, from maps keyed by filter name.
std::optional<std::string> contentFilterCategory(const std::vector<Json> &sources);

}  // namespace lazycode::ai::protocols::shared
