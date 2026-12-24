#include "ai/text_runtime.hpp"

#include <algorithm>
#include <deque>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/route/executor.hpp"
#include "ai/tool_updates.hpp"
#include "schema/codec.hpp"
#include "util/stream.hpp"

namespace lazycode::ai::text_runtime {
namespace {

using schema::AIError;
using schema::AssistantMessage;
using schema::Finish;
using schema::FinishDetails;
using schema::FinishReason;
using schema::InvalidRequest;
using schema::Message;
using schema::PartialResponse;
using schema::StreamEvent;
using schema::TextResponse;
using schema::ToolCallPart;
using schema::ToolInputError;
using schema::Usage;

AIError invalidRequest(const std::string &message) {
  InvalidRequest reason;
  reason.message = message;
  return AIError{reason, std::nullopt};
}

EventStream errorStream(AIError error) {
  return EventStream([error = std::move(error)]() mutable
                         -> asio::awaitable<EventStream::Item> {
    co_return EventStream::Item::err(std::move(error));
  });
}

Result<Request, AIError> prepareInput(const text::RequestInput &input) {
  using Outcome = Result<Request, AIError>;
  try {
    return Outcome::ok(text::request(input));
  } catch (const AIError &error) {
    return Outcome::err(error);
  } catch (const lazycode::schema::DecodeFailure &failure) {
    InvalidRequest reason;
    reason.message = failure.error.message();
    return Outcome::err(AIError{reason, std::nullopt});
  }
}

// One completed step: its response, invalid tool input events, and finish
// event (without its message and usage overrides).
struct Step {
  TextResponse response;
  std::vector<ToolInputError> invalid;
  Finish finish;
};

using After = std::function<EventStream(const Step &)>;

EventStream stepStream(const Service &service, const Request &request, std::optional<double> index,
                       const StreamOptions &options, After after) {
  struct State {
    Service service;
    Request request;
    std::optional<double> index;
    StreamOptions options;
    After after;
    bool sourceInitialized = false;
    EventStream source;
    schema::ResponseState fold = schema::ResponseFold::empty();
    std::optional<Finish> finish;
    bool startedStep = false;
    bool sourceDone = false;
    bool afterComputed = false;
    std::optional<EventStream> next;
    std::deque<StreamEvent> pending;
    bool done = false;
  };
  auto state = std::make_shared<State>(State{service, request, index, options, std::move(after)});
  return EventStream([state]() mutable -> asio::awaitable<EventStream::Item> {
    using Item = EventStream::Item;
    if (state->done) co_return Item::ok(std::nullopt);
    if (!state->sourceInitialized) {
      state->sourceInitialized = true;
      if (!state->service.stream) {
        state->done = true;
        co_return Item::err(invalidRequest("The AI service has no stream operation"));
      }
      state->source = state->service.stream(state->request, state->options);
    }
    while (true) {
      if (!state->pending.empty()) {
        StreamEvent event = std::move(state->pending.front());
        state->pending.pop_front();
        co_return Item::ok(std::move(event));
      }
      if (state->sourceDone) {
        if (!state->afterComputed) {
          state->afterComputed = true;
          auto response = schema::ResponseFold::complete(state->fold);
          if (response && state->finish) {
            Step step{std::move(*response), state->fold.invalid, *state->finish};
            EventStream next = state->after(step);
            if (state->index) {
              schema::StepFinish stepFinish;
              stepFinish.reason = state->finish->reason;
              stepFinish.detail = state->finish->detail;
              stepFinish.raw = state->finish->raw;
              stepFinish.index = *state->index;
              stepFinish.usage = state->finish->usage;
              stepFinish.native = state->finish->native;
              if (!state->startedStep) {
                state->startedStep = true;
                schema::StepStart start;
                start.index = *state->index;
                state->pending.push_back(schema::stream_event::stepStart(start));
              }
              state->pending.push_back(schema::stream_event::stepFinish(stepFinish));
            }
            state->next = std::move(next);
          } else {
            state->done = true;
            co_return Item::ok(std::nullopt);
          }
          continue;
        }
        if (!state->next) {
          state->done = true;
          co_return Item::ok(std::nullopt);
        }
        auto item = co_await state->next->next();
        if (!item) {
          state->done = true;
          co_return Item::err(std::move(item).error());
        }
        if (!item->has_value()) {
          state->done = true;
          co_return Item::ok(std::nullopt);
        }
        co_return Item::ok(std::move(**item));
      }
      auto item = co_await state->source.next();
      if (!item) {
        state->done = true;
        auto error = schema::withPartial(std::move(item).error(), schema::ResponseFold::partial(state->fold));
        co_return Item::err(std::move(error));
      }
      if (!item->has_value()) {
        state->sourceDone = true;
        continue;
      }
      StreamEvent event = std::move(**item);
      schema::ResponseFold::reduce(state->fold, event);
      if (auto *finish = std::get_if<Finish>(&event)) {
        state->finish = *finish;
        continue;
      }
      if (state->index && !state->startedStep) {
        state->startedStep = true;
        schema::StepStart start;
        start.index = *state->index;
        state->pending.push_back(schema::stream_event::stepStart(start));
      }
      state->pending.push_back(std::move(event));
    }
  });
}

std::string toolInputName(const text::ToolInput &item) {
  if (const auto *tool = std::get_if<tool::Tool>(&item)) return tool->name;
  if (const auto *entry = std::get_if<schema::ToolEntry>(&item)) return lazycode::ai::nameOf(*entry);
  const auto &json = std::get<lazycode::schema::Json>(item);
  if (json.is_object() && json.contains("name") && json["name"].is_string())
    return json["name"].get<std::string>();
  return {};
}

std::vector<text::ToolInput> foldToolInputs(const std::vector<text::ToolInput> &current,
                                            const schema::ToolChanges &changes) {
  std::vector<std::pair<std::string, text::ToolInput>> added;
  for (const auto &entry : changes.add) {
    text::ToolInput item(entry);
    const std::string name = toolInputName(item);
    const auto found =
        std::find_if(added.begin(), added.end(), [&](const auto &pair) { return pair.first == name; });
    if (found != added.end()) {
      found->second = std::move(item);
    } else {
      added.emplace_back(name, std::move(item));
    }
  }
  std::vector<text::ToolInput> kept;
  for (const auto &item : current) {
    const std::string name = toolInputName(item);
    if (std::find(changes.remove.begin(), changes.remove.end(), name) != changes.remove.end()) continue;
    const auto replacement =
        std::find_if(added.begin(), added.end(), [&](const auto &pair) { return pair.first == name; });
    kept.push_back(replacement == added.end() ? item : replacement->second);
  }
  std::vector<text::ToolInput> out = kept;
  for (const auto &pair : added) {
    const bool declared = std::any_of(kept.begin(), kept.end(),
                                      [&](const auto &item) { return toolInputName(item) == pair.first; });
    if (!declared) out.push_back(pair.second);
  }
  return out;
}

std::vector<tool::Tool> runnableTools(const LoopInput &input) {
  std::vector<text::ToolInput> current = input.tools;
  for (const auto &item : input.messages) {
    Message message = std::holds_alternative<Message>(item)
                          ? std::get<Message>(item)
                          : schema::makeMessage(std::get<lazycode::schema::Json>(item));
    if (const auto *system = std::get_if<schema::SystemMessage>(&message)) {
      if (system->tools) current = foldToolInputs(current, *system->tools);
    }
  }
  std::vector<tool::Tool> out;
  for (auto &item : current) {
    if (auto *tool = std::get_if<tool::Tool>(&item)) out.push_back(std::move(*tool));
  }
  return out;
}

struct LoopContext {
  Service service;
  std::vector<tool::Tool> tools;
  std::function<bool(const std::vector<TextResponse> &)> until;
  StreamOptions options;
};

EventStream driveLoop(const LoopContext &context, Request request, std::vector<TextResponse> steps,
                      std::optional<Usage> usage) {
  const double index = static_cast<double>(steps.size());
  return stepStream(
      context.service, request, index, context.options,
      [context, request, steps = std::move(steps), usage, index](const Step &step) -> EventStream {
        const auto total = addUsage(usage, step.response.usage);
        const auto calls = loop::pendingCalls(step.response, step.invalid);
        std::vector<TextResponse> done = steps;
        done.push_back(step.response);
        if (calls.empty() || (context.until && context.until(done))) {
          Finish finish;
          finish.reason = step.finish.reason;
          finish.detail = step.finish.detail;
          finish.raw = step.finish.raw;
          finish.native = step.finish.native;
          finish.usage = total;
          finish.message = step.response.message;
          return lazycode::util::fromArray<StreamEvent, AIError>(
              std::vector<StreamEvent>{schema::stream_event::finish(finish)});
        }
        struct AfterState {
          bool started = false;
          bool done = false;
          std::deque<StreamEvent> pending;
          std::optional<EventStream> next;
        };
        auto state = std::make_shared<AfterState>();
        (void)index;
        return EventStream([context, request, response = step.response, calls, done = std::move(done), total,
                            state]() mutable -> asio::awaitable<EventStream::Item> {
          using Item = EventStream::Item;
          if (state->done) co_return Item::ok(std::nullopt);
          if (!state->started) {
            state->started = true;
            auto outcome = co_await tool_runtime::runTools(context.tools, calls);
            if (!outcome) {
              state->done = true;
              co_return Item::err(std::move(outcome).error());
            }
            auto results = std::move(outcome).value();
            for (auto &result : results) {
              for (auto &event : result.events) state->pending.push_back(std::move(event));
            }
            Request nextRequest = loop::nextRequest(request, response, calls, results);
            state->next = driveLoop(context, std::move(nextRequest), done, total);
          }
          while (true) {
            if (!state->pending.empty()) {
              StreamEvent event = std::move(state->pending.front());
              state->pending.pop_front();
              co_return Item::ok(std::move(event));
            }
            if (!state->next) {
              state->done = true;
              co_return Item::ok(std::nullopt);
            }
            auto item = co_await state->next->next();
            if (!item) {
              state->done = true;
              co_return Item::err(std::move(item).error());
            }
            if (!item->has_value()) {
              state->done = true;
              co_return Item::ok(std::nullopt);
            }
            co_return Item::ok(std::move(**item));
          }
        });
      });
}

std::optional<std::string> plainInputProblem(const text::RequestInput &input) {
  if (input.toolsProvided || !input.tools.empty())
    return "takes plain input without `tools`, not a built `LLMRequest`";
  if (input.toolChoice.has_value()) return "takes plain input without `toolChoice`";
  for (const auto &item : input.messages) {
    try {
      Message message = std::holds_alternative<Message>(item)
                            ? std::get<Message>(item)
                            : schema::makeMessage(std::get<lazycode::schema::Json>(item));
      if (const auto *system = std::get_if<schema::SystemMessage>(&message)) {
        if (system->tools && !system->tools->add.empty())
          return "cannot declare tools in `messages` (`Message.tools`)";
      }
    } catch (const lazycode::schema::DecodeFailure &) {
      // The request builder will report malformed messages.
    }
  }
  return std::nullopt;
}

ToolCallPart invalidCall(const ToolInputError &event) {
  return ToolCallPart{event.id, event.name, event.nameSpace, lazycode::schema::Json::object(),
                      std::nullopt, std::nullopt, std::nullopt};
}

}  // namespace

std::optional<Usage> addUsage(const std::optional<Usage> &total, const std::optional<Usage> &step) {
  return loop::addUsage(total, step);
}

Result<Request, AIError> prepare(const text::RequestInput &input) { return prepareInput(input); }

std::optional<AIError> incompleteAnswer(const TextResponse &response) {
  const FinishDetails &finish = response.finish;
  if (finish.reason == FinishReason::stop) return std::nullopt;
  const std::optional<PartialResponse> partial = schema::ResponseFold::partialOf(response.message);
  const std::string detail = finish.detail ? ": " + *finish.detail : "";
  std::string message;
  switch (finish.reason) {
    case FinishReason::length:
      message = "The model stopped at its output limit before finishing";
      break;
    case FinishReason::content_filter:
      message = finish.raw && *finish.raw == "refusal"
                    ? "The model refused" + detail
                    : "A content filter stopped the model before it finished" + detail;
      break;
    case FinishReason::tool_calls:
      message = "The model called a tool instead of answering";
      break;
    case FinishReason::error:
      message = "The provider stopped with an error" + (finish.raw ? " (" + *finish.raw + ")" : "");
      break;
    case FinishReason::unknown:
      message = "The model stopped without saying why" + (finish.raw ? " (" + *finish.raw + ")" : "");
      break;
    case FinishReason::stop:
      break;
  }
  schema::Incomplete reason;
  reason.message = std::move(message);
  reason.finish = finish;
  return AIError{reason, partial};
}

asio::awaitable<Result<TextResponse, AIError>> generate(const Service &service, const Request &request,
                                                        const StreamOptions &options) {
  using Outcome = Result<TextResponse, AIError>;
  if (service.generate) co_return co_await service.generate(request, options);
  if (!service.stream) co_return Outcome::err(invalidRequest("The AI service has no stream operation"));
  co_return co_await route::client::generateWith(service.stream, request, options);
}

asio::awaitable<Result<TextResponse, AIError>> generate(const Service &service, const text::RequestInput &input,
                                                        const StreamOptions &options) {
  using Outcome = Result<TextResponse, AIError>;
  auto prepared = prepareInput(input);
  if (!prepared) co_return Outcome::err(std::move(prepared).error());
  co_return co_await generate(service, prepared.value(), options);
}

EventStream stream(const Service &service, const Request &request, const StreamOptions &options) {
  return stepStream(service, request, std::nullopt, options, [](const Step &step) -> EventStream {
    Finish finish = step.finish;
    finish.usage = step.response.usage;
    finish.message = step.response.message;
    return lazycode::util::fromArray<StreamEvent, AIError>(
        std::vector<StreamEvent>{schema::stream_event::finish(finish)});
  });
}

EventStream stream(const Service &service, const text::RequestInput &input, const StreamOptions &options) {
  auto prepared = prepareInput(input);
  if (!prepared) return errorStream(std::move(prepared).error());
  return stream(service, prepared.value(), options);
}

asio::awaitable<Result<std::string, AIError>> text(const Service &service, const Request &request,
                                                   const StreamOptions &options) {
  using Outcome = Result<std::string, AIError>;
  (void)service;
  (void)request;
  (void)options;
  co_return Outcome::err(invalidRequest(
      "ai.text takes plain input without `tools`, not a built `LLMRequest`; use `ai.generate`, `ai.stream`, or "
      "`ai.loop` instead"));
}

asio::awaitable<Result<std::string, AIError>> text(const Service &service, const text::RequestInput &input,
                                                   const StreamOptions &options) {
  using Outcome = Result<std::string, AIError>;
  if (const auto problem = plainInputProblem(input)) {
    co_return Outcome::err(invalidRequest(
        "ai.text " + *problem + "; use `ai.generate`, `ai.stream`, or `ai.loop` instead"));
  }
  auto response = co_await generate(service, input, options);
  if (!response) co_return Outcome::err(std::move(response).error());
  if (auto failure = incompleteAnswer(response.value())) {
    co_return Outcome::err(std::move(*failure));
  }
  co_return Outcome::ok(schema::text(Message(response.value().message)));
}

EventStream loop(const Service &service, const LoopInput &input, const StreamOptions &options) {
  auto prepared = prepareInput(input);
  if (!prepared) return errorStream(std::move(prepared).error());
  std::vector<tool::Tool> tools;
  try {
    tools = runnableTools(input);
  } catch (const lazycode::schema::DecodeFailure &failure) {
    InvalidRequest reason;
    reason.message = failure.error.message();
    return errorStream(AIError{reason, std::nullopt});
  }
  LoopContext context{service, std::move(tools), input.until, options};
  return driveLoop(context, prepared.value(), {}, std::nullopt);
}

asio::awaitable<Result<Collected, AIError>> collect(EventStream source) {
  using Outcome = Result<Collected, AIError>;
  std::vector<TextResponse> steps;
  std::vector<Message> messages;
  schema::ResponseState fold = schema::ResponseFold::empty();
  bool betweenSteps = false;
  long long assistant = -1;
  std::vector<ToolCallPart> invalid;
  std::optional<Finish> finish;
  const auto close = [&](const FinishDetails &details, const std::optional<Usage> &usage) {
    steps.push_back(schema::ResponseFold::result(fold.message(), usage ? usage : fold.usage, details));
    messages.push_back(Message(fold.message()));
    assistant = static_cast<long long>(messages.size()) - 1;
    invalid.clear();
    for (const auto &event : fold.invalid) invalid.push_back(invalidCall(event));
    fold = schema::ResponseFold::empty();
  };
  while (true) {
    auto item = co_await source.next();
    if (!item) co_return Outcome::err(std::move(item).error());
    if (!item->has_value()) break;
    const StreamEvent &event = **item;
    if (const auto *finished = std::get_if<Finish>(&event)) {
      if (!betweenSteps) close(schema::ResponseFold::finish(*finished), finished->usage);
      finish = *finished;
      continue;
    }
    if (const auto *result = std::get_if<schema::ToolResult>(&event); result != nullptr && betweenSteps) {
      const auto found = std::find_if(invalid.begin(), invalid.end(),
                                      [&](const ToolCallPart &call) { return call.id == result->id; });
      if (found != invalid.end() && assistant >= 0 &&
          std::holds_alternative<AssistantMessage>(messages[static_cast<std::size_t>(assistant)])) {
        auto &previous = std::get<AssistantMessage>(messages[static_cast<std::size_t>(assistant)]);
        previous.content.push_back(schema::AssistantPart(*found));
      }
      schema::ToolResultPart part;
      part.id = result->id;
      part.name = result->name;
      part.nameSpace = result->nameSpace;
      part.result = result->result;
      part.native = result->native;
      messages.push_back(schema::Message(schema::makeTool({std::move(part)})));
      continue;
    }
    if (std::holds_alternative<schema::StepStart>(event)) betweenSteps = false;
    schema::ResponseFold::reduce(fold, event);
    if (std::holds_alternative<schema::StepFinish>(event)) {
      const auto &stepFinish = std::get<schema::StepFinish>(event);
      close(schema::ResponseFold::finish(stepFinish), stepFinish.usage);
      betweenSteps = true;
    }
  }
  if (!finish || steps.empty()) {
    co_return Outcome::err(route::executor::incompleteStreamError("The stream ended without a finish event."));
  }
  const auto last = steps.size() - 1;
  Collected out;
  out.message = steps[last].message;
  out.steps = std::move(steps);
  out.messages = std::move(messages);
  out.usage = finish->usage;
  out.finish = schema::ResponseFold::finish(*finish);
  co_return Outcome::ok(std::move(out));
}

}  // namespace lazycode::ai::text_runtime
