#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "ai/provider_error.hpp"
#include "provider_error_helpers.hpp"

using namespace provider_error_test;

TEST_CASE("classifies provider token limit messages as context overflow", "[provider-error]") {
  const std::vector<std::string> messages = {
      "tokens in request more than max tokens allowed",
      "Requested token count exceeds the model's maximum context length of 131072 tokens.",
      "Requested input length 600010 exceeds maximum input length 131071",
      "Input length (265330) exceeds model's maximum context length (262144).",
      "Input length 131393 exceeds the maximum allowed input length of 131040 tokens.",
      "The input (516368 tokens) is longer than the model's context length (262144 tokens).",
      "The input is longer than the model's context length trace_id: 39d8c3a5c6c91dbc8dd9055f0b37e084",
      "Prompt has 5,958,968 tokens, but the configured context size is 256,000 tokens",
      "Range of input length should be [1, 129024]",
      "Too many tokens",
      "Input validation error: `inputs` tokens + `max_new_tokens` must be <= 131073. Given: 600035 `inputs` tokens and 16 `max_new_tokens`",
      "Token limit exceeded",
      "Prompt exceeds max length",
      "The input is too long for the selected model.",
      "This text request is too large for the model's configured input limit.",
      "[400003] Input tokens exceed the model context limit.",
      "The number of input tokens exceeds the model's context limit.",
      "litellm.ContextWindowExceededError: litellm.BadRequestError: litellm._pre_call_checks: Context Window exceeded for given call. No models have context window large enough for this call.",
  };
  for (const auto &message : messages) {
    INFO(message);
    REQUIRE(pe::isContextOverflowMessage(message));
  }
}

TEST_CASE("classifies Tencent's 400003 passed through OpenCode Go as context overflow", "[provider-error]") {
  const Json go = json(
      R"({"error":{"type":"server_error","message":"Upstream request failed: [400003] Input tokens exceed the model context limit."}})");
  REQUIRE(classifyTag({.message = go["error"]["message"].get<std::string>(), .status = 400, .rawBody = go.dump()}) ==
          "ContextOverflow");
}

TEST_CASE("classifies Anthropic request_too_large as payload-too-large", "[provider-error]") {
  REQUIRE(classifyTag({.message =
                           R"({"error":{"type":"request_too_large","message":"Request exceeds the maximum size"}})",
                       .status = 400}) == "PayloadTooLarge");
  REQUIRE(pe::isContextOverflowMessage("413 status code (no body)"));
}

TEST_CASE("classifies generic request size failures separately from context overflow", "[provider-error]") {
  const std::vector<std::string> tags = {
      classifyTag({.message = "request too large", .status = 413}),
      classifyTag({.message = "upstream request entity too large", .status = 502}),
  };
  REQUIRE(tags == std::vector<std::string>{"PayloadTooLarge", "PayloadTooLarge"});
}

TEST_CASE("classifies HTTP 400 request byte limits and oversized 413 TPM requests as payload-too-large",
          "[provider-error]") {
  const std::string body = Json{{"error",
                                 {
                                     {"type", "invalid_request_error"},
                                     {"code", "context_length_exceeded"},
                                     {"message", "Request bodies must be at most 64 MiB. Please reduce the length of the messages or attachments."},
                                 }}}
                               .dump();
  const std::vector<pe::ProviderFailure> byteFailures = {
      {.message = "Upstream request failed: [invalid_request_error] decoded body exceeds 50331648 bytes",
       .status = 400},
      {.message = "The message size (30037042 bytes) exceeds 30.000MB limit.", .status = 400},
      {.message = "request body too large, must be less than 20MB", .status = 400},
      {.message = "Request size exceeds the limit of 20MB", .status = 400},
      {.message = "Request bodies must be at most 64 MiB. Please reduce the length of the messages or attachments.",
       .status = 413,
       .rawBody = body},
      {.message = "Request exceeds the maximum size", .status = 400},
  };
  for (const auto &input : byteFailures) {
    INFO(input.message);
    REQUIRE(classifyTag(input) == "PayloadTooLarge");
  }

  // A single-request 413 TPM cannot succeed by waiting, so compaction recovers.
  REQUIRE(classifyTag({.message =
                           "Request too large for model `qwen/qwen3.8-27b` on input tokens per minute (ITPM): Limit 7000, Requested 7362, please reduce your message size and try again.",
                       .status = 413}) == "PayloadTooLarge");
}

TEST_CASE("classifies Copilot's 408 user_request_timeout as payload-too-large but keeps plain 408s retryable",
          "[provider-error]") {
  const std::string message = "Timed out reading request body. Try again, or use a smaller request size.";
  const std::string rawBody = Json{{"error", {{"message", message}, {"code", "user_request_timeout"}}}}.dump();
  const std::vector<std::string> tags = {
      classifyTag({.message = message, .status = 408, .rawBody = rawBody}),
      classifyTag({.message = "Request Timeout",
                   .status = 408,
                   .rawBody = Json{{"error", {{"message", "Request Timeout"}, {"code", "user_request_timeout"}}}}
                                 .dump()}),
      classifyTag({.message = message, .status = 408}),
  };
  REQUIRE(tags == std::vector<std::string>{"PayloadTooLarge", "PayloadTooLarge", "PayloadTooLarge"});
  REQUIRE(classifyTag({.message = "Request Timeout", .status = 408}) == "Provider");
}

TEST_CASE("classifies media count limit rejections without matching single-file or generation limits",
          "[provider-error]") {
  const std::vector<std::string> mediaFailures = {
      "Invalid data for image - reason too many images in request (max 32)",
      "Too many images in request: 35 > 30",
      "Upstream request failed: [invalid_request_error] request contains 52 images, exceeding the maximum of 50 allowed per request",
      "Total number of images exceeds the maximum allowed of 20.",
      "At most 8 image(s) may be provided in one prompt.",
      "Upstream request failed: [invalid_parameter] Image count exceeds limit: 101 (max: 100)",
      "Exceeded maximum number of images (50) allowed in the request.",
      "Upstream request failed: [invalid_request_error] .messages[24]: Too many images: max 600 images per request, got 601",
      "The request failed because the number of the input image (54) exceeds the limit (50).",
      "Upstream request failed: [bad_request] This turn adds 111 images; this model takes at most 4 new images per turn.",
      "Upstream request failed: [invalid_request_error] Too many PDFs in request: 6 > 3",
      "Upstream request failed: [too_many_videos] A request may include one video, earlier messages included.",
      "Too much media: 0 document pages + 102 images > 100",
      "too many images and documents: 104 + 1 > 100",
      "too much media",
  };
  for (const auto &message : mediaFailures) {
    INFO(message);
    REQUIRE(classifyTag({.message = message, .status = 400}) == "MediaLimit");
  }

  const std::vector<std::string> nonMediaCount = {
      "PDF has 501 pages, which exceeds the 100-page limit.",
      "Image total pixels exceeds maximum allowed size (5242880px), actual: 5529600px",
      "The image you provided requires 47628 patches after processing, exceeding the limit of 30000.",
      "messages.12.content.1.image.source.base64: image exceeds 10 MB maximum",
      "Image exceeds the maximum image size of 5MB",
      "image exceeds the maximum allowed image dimensions of 8000x8000 pixels",
      "The number of image tokens (9000) exceeds the maximum allowed",
      "too many PDF pages: max 100",
      "You've reached your image generation limit.",
      "You have reached your daily limit of 10 images.",
      "Model supports at most 8192 output tokens",
  };
  for (const auto &message : nonMediaCount) {
    INFO(message);
    REQUIRE(classifyTag({.message = message, .status = 400}) != "MediaLimit");
  }
}

TEST_CASE("does not classify rate limits as context overflow", "[provider-error]") {
  const std::vector<std::string> messages = {
      "Throttling error: Too many tokens, please wait before trying again.",
      "Rate limit exceeded, please retry after 30 seconds.",
      "Too many requests. Please slow down.",
  };
  for (const auto &message : messages) {
    INFO(message);
    REQUIRE(!pe::isContextOverflowMessage(message));
  }
}

TEST_CASE("classifies V1 plain-text rate limit fallbacks", "[provider-error]") {
  const std::vector<std::string> tags = {
      classifyTag({.message = "Request rate increased too quickly"}),
      classifyTag({.message = "Rate limit exceeded, please try again later"}),
      classifyTag({.message = "Too many requests, please slow down"}),
  };
  REQUIRE(tags == std::vector<std::string>{"RateLimit", "RateLimit", "RateLimit"});
}

TEST_CASE("classifies V1 JSON rate limit fallbacks", "[provider-error]") {
  const std::vector<std::string> tags = {
      classifyTag({.message = R"({"type":"error","error":{"type":"too_many_requests"}})"}),
      classifyTag({.message = R"({"type":"error","error":{"code":"rate_limit_exceeded"}})"}),
      classifyTag({.message = R"({"code":"bad_request","error":{"code":"rate_limit_exceeded"}})"}),
      classifyTag({.message = R"({"type":"error","error":{"code":"unknown","type":"too_many_requests"}})"}),
  };
  REQUIRE(tags == std::vector<std::string>{"RateLimit", "RateLimit", "RateLimit", "RateLimit"});
}

TEST_CASE("classifies V1 overloaded provider codes", "[provider-error]") {
  const std::vector<std::string> tags = {
      classifyTag({.message = R"({"code":"resource_exhausted"})"}),
      classifyTag({.message = R"({"code":"service_unavailable"})"}),
      classifyTag({.message = R"({"code":"slow_down"})"}),
  };
  REQUIRE(tags == std::vector<std::string>{"Provider", "Provider", "Provider"});
}

TEST_CASE("classifies retryable server messages as provider internal", "[provider-error]") {
  const std::vector<std::string> messages = {
      "The model is currently at capacity due to high demand. Please try again in a few minutes, or use a higher service tier for priority processing.",
      "Try again",
      "Please retry your request shortly.",
      "You can retry the request.",
      "Try your request again.",
      "The service is temporarily at capacity.",
      "The model is overloaded.",
      "Service unavailable",
      "Internal server error",
      "The server is busy.",
      "Provider returned error",
      "Provider returned an error",
      "ResourceExhausted",
      "Upstream connection failed",
      "Exceeded request buffer limit while retrying upstream",
    };
  for (const auto &message : messages) {
    INFO(message);
    REQUIRE(classifyTag({.message = message}) == "Provider");
  }
  REQUIRE(classifyTag({.message = "Provider request failed", .rawBody = "Please try again later."}) == "Provider");
}

TEST_CASE("prioritizes specific failures over retryable server text", "[provider-error]") {
  const std::vector<std::string> tags = {
      classifyTag({.message = "Invalid credentials, try again", .status = 401}),
      classifyTag({.message = "Quota exceeded, try again", .status = 429}),
      classifyTag({.message = "Rate limit exceeded, try again"}),
      classifyTag({.message = "Upstream request failed: validation failed", .status = 400}),
      classifyTag({.message = "Try again", .status = 200}),
  };
  REQUIRE(tags == std::vector<std::string>{"Authentication", "QuotaExceeded", "RateLimit", "InvalidRequest",
                                          "Provider"});
}

TEST_CASE("classifies Azure content filter rejections by their structured codes", "[provider-error]") {
  const std::string message = "The response was filtered";
  const std::string azure =
      Json{{"error",
            {{"message", message},
             {"type", nullptr},
             {"param", "prompt"},
             {"code", "content_filter"},
             {"status", 400},
             {"innererror", {{"code", "ResponsibleAIPolicyViolation"}, {"content_filter_result", Json::object()}}}}}}
          .dump();
  const std::string innerOnly =
      Json{{"error",
            {{"message", message},
             {"code", nullptr},
             {"innererror", {{"code", "ResponsibleAIPolicyViolation"}}}}}}
          .dump();

  REQUIRE(classifyTag({.message = message, .status = 400, .rawBody = azure}) == "ContentFilter");
  REQUIRE(classifyTag({.message = message, .status = 400, .rawBody = innerOnly}) == "ContentFilter");
}

TEST_CASE("classifies policy rejections that reuse generic request codes by the provider explanation",
          "[provider-error]") {
  const Json openai = {
      {"error",
       {{"message",
         "Invalid prompt: your prompt was flagged as potentially violating our usage policy. Please try again with a different prompt."},
        {"type", "invalid_request_error"},
        {"param", nullptr},
        {"code", "invalid_prompt"}}}};
  const Json anthropic = {
      {"type", "error"},
      {"error", {{"type", "invalid_request_error"}, {"message", "Output blocked by content filtering policy"}}}};

  const std::vector<std::string> tags = {
      classifyTag({.message = openai["error"]["message"].get<std::string>(),
                   .status = 400,
                   .rawBody = openai.dump()}),
      classifyTag({.message = anthropic["error"]["message"].get<std::string>(),
                   .status = 400,
                   .rawBody = anthropic.dump()}),
  };
  REQUIRE(tags == std::vector<std::string>{"ContentFilter", "ContentFilter"});
}

TEST_CASE("classifies OpenRouter typed policy errors across its API skins", "[provider-error]") {
  const Json chat = {
      {"id", "gen-abc123"},
      {"object", "chat.completion.chunk"},
      {"error",
       {{"code", 403},
        {"message", "Your input was flagged"},
        {"metadata",
         {{"error_type", "content_policy_violation"}, {"reasons", {"violence"}}, {"flagged_input", "..."}}}}},
      {"choices", {{{"index", 0}, {"delta", {{"content", ""}}}, {"finish_reason", "error"}}}},
  };
  const Json responses = {
      {"type", "response.failed"},
      {"response",
       {{"id", "resp_abc123"},
        {"status", "failed"},
        {"error", {{"code", "image_content_policy_violation"}, {"message", "Your input was flagged"}}},
        {"error_type", "content_policy_violation"}}},
  };
  const Json messages = {
      {"type", "error"},
      {"error",
       {{"type", "invalid_request_error"}, {"message", "Claude refused to respond"}, {"error_type", "refusal"}}},
  };

  const std::vector<std::string> tags = {
      classifyTag({.message = chat["error"]["message"].get<std::string>(),
                   .status = 403,
                   .rawBody = chat.dump()}),
      classifyTag({.message = responses["response"]["error"]["message"].get<std::string>(),
                   .rawBody = responses.dump()}),
      classifyTag({.message = messages["error"]["message"].get<std::string>(), .rawBody = messages.dump()}),
  };
  REQUIRE(tags == std::vector<std::string>{"ContentFilter", "ContentFilter", "ContentFilter"});
}

TEST_CASE("classifies OpenAI cyber policy refusals before and during a stream", "[provider-error]") {
  const std::string message =
      "This content was flagged for possible cybersecurity risk. If this seems wrong, try rephrasing your request.";
  const Json http = {
      {"error", {{"message", message}, {"type", "invalid_request_error"}, {"param", nullptr}, {"code", "cyber_policy"}}}};
  const Json frame = {{"type", "error"},
                      {"sequence_number", 1},
                      {"code", "cyber_policy"},
                      {"message", message},
                      {"param", nullptr}};

  const std::vector<std::string> tags = {
      classifyTag({.message = message, .status = 400, .rawBody = http.dump()}),
      classifyTag({.message = "cyber_policy: " + message, .rawBody = frame.dump()}),
  };
  REQUIRE(tags == std::vector<std::string>{"ContentFilter", "ContentFilter"});
}

TEST_CASE("classifies Alibaba Model Studio data inspection failures and xAI Imagine and MiniMax video moderation",
          "[provider-error]") {
  const Json alibaba = {
      {"request_id", "1537ecc9-6873-93f7-9865-6fe4eb1d7851"},
      {"code", "DataInspectionFailed"},
      {"message", "Green net check failed for text (input): Input data may contain inappropriate content."},
  };
  const Json xai = {
      {"code", "imagine:content-moderated"},
      {"error", "Generated video rejected by content moderation."},
      {"usage", {{"cost_in_usd_ticks", 400000000}}},
  };
  const Json minimax = {
      {"type", "error"},
      {"error",
       {{"type", "unprocessable_entity_error"},
        {"message", "video description contains sensitive content (1026)"},
        {"http_code", "422"}}},
  };

  const std::vector<std::string> tags = {
      classifyTag({.message = alibaba["message"].get<std::string>(), .status = 400, .rawBody = alibaba.dump()}),
      classifyTag({.message = xai["error"].get<std::string>(), .status = 400, .rawBody = xai.dump()}),
      classifyTag({.message = minimax["error"]["message"].get<std::string>(),
                   .status = 422,
                   .rawBody = minimax.dump()}),
  };
  REQUIRE(tags == std::vector<std::string>{"ContentFilter", "ContentFilter", "ContentFilter"});
}

TEST_CASE("classifies NewAPI word-filter rejections reported as HTTP 500", "[provider-error]") {
  const std::string message =
      "Internal server error. Please try again later. (request id: 2026120116251656541766aDkhDqmh)";
  const Json newapi = {
      {"error",
       {{"message", message}, {"type", "api_error"}, {"param", ""}, {"code", "sensitive_words_detected"}}},
      {"id", 33712},
      {"org_id", ""},
      {"role", 1},
  };

  const auto reason = pe::classifyProviderFailure({.message = message, .status = 500, .rawBody = newapi.dump()});
  REQUIRE(tagOf(reason) == "ContentFilter");
  REQUIRE(!errorOf(reason).isRetryable());
}

TEST_CASE("classifies OpenAI image moderation blocks directly and through the Vercel AI Gateway",
          "[provider-error]") {
  const std::string message =
      "Your request was rejected by the safety system. If you believe this is an error, contact us at help.openai.com and include the request ID req_123.";
  Json openai = Json::object();
  openai["error"] = {
      {"message", message},
      {"type", "image_generation_user_error"},
      {"param", nullptr},
      {"code", "moderation_blocked"},
      {"moderation_details", {{"moderation_stage", "input"}, {"categories", {"other"}}}}};
  // The gateway keeps OpenAI's message but replaces its type and drops the code.
  Json vercel = Json::object();
  vercel["error"] = {
      {"message", message},
      {"type", "AI_APICallError"},
      {"param",
       {{"error", message},
        {"statusCode", 400},
        {"name", "AI_APICallError"},
        {"message", message},
        {"isRetryable", false}}}};

  const std::vector<std::string> tags = {
      classifyTag({.message = openai["error"]["message"].get<std::string>(),
                   .status = 400,
                   .rawBody = openai.dump()}),
      classifyTag({.message = vercel["error"]["message"].get<std::string>(),
                   .status = 400,
                   .rawBody = vercel.dump()}),
  };
  REQUIRE(tags == std::vector<std::string>{"ContentFilter", "ContentFilter"});
}

TEST_CASE("recovers policy codes that OpenCode Zen preserves only in its message label", "[provider-error]") {
  const Json zen = {
      {"error",
       {{"type", "server_error"},
        {"message", "Upstream request failed: [content_filter] The response was filtered"}}},
  };

  REQUIRE(classifyTag({.message = zen["error"]["message"].get<std::string>(),
                       .status = 400,
                       .rawBody = zen.dump()}) == "ContentFilter");
}

TEST_CASE("classifies Gemini terms-of-use refusals as policy rejections, not authentication failures",
          "[provider-error]") {
  const std::string message = "Request rejected in accordance with our terms of use and policies.";
  const Json gemini = {{"error", {{"code", 403}, {"message", message}, {"status", "PERMISSION_DENIED"}}}};
  const Json zen = {
      {"error", {{"type", "server_error"}, {"message", "Upstream request failed: [403] " + message}}},
  };

  const std::vector<std::string> tags = {
      classifyTag({.message = gemini["error"]["message"].get<std::string>(),
                   .status = 403,
                   .rawBody = gemini.dump()}),
      classifyTag({.message = zen["error"]["message"].get<std::string>(),
                   .status = 403,
                   .rawBody = zen.dump()}),
  };
  REQUIRE(tags == std::vector<std::string>{"ContentFilter", "ContentFilter"});
}

TEST_CASE("keeps invalid_prompt schema validation failures as invalid requests", "[provider-error]") {
  const std::string message =
      std::string("SubmitRequestFailure: code=-32602, msg=219 validation errors for ResponsesRequest\n") +
      "input.list[union[EasyInputMessageParam,ResponseComputerToolCallParam]].2.ResponseComputerToolCallParam.pending_safety_checks\n"
      "  Field required [type=missing, input_value={'content': [" "...], 'role': 'assistant', 'type': 'message'}, input_type=dict]";
  const auto reason = pe::classifyProviderFailure(
      {.message = message,
       .status = 200,
       .rawBody = Json{{"response",
                        {{"status", "failed"}, {"error", {{"code", "invalid_prompt"}, {"message", message}}}}}}
                      .dump()});
  REQUIRE(tagOf(reason) == "InvalidRequest");
}

TEST_CASE("does not infer content policy from policy phrases outside the provider explanation",
          "[provider-error]") {
  const auto reason = pe::classifyProviderFailure(
      {.message = "Provider request failed with HTTP 400",
       .status = 400,
       .rawBody = Json{{"error", {{"message", "Unknown parameter: content_policy_id"}}}}.dump()});
  REQUIRE(tagOf(reason) == "InvalidRequest");
}

TEST_CASE("classifies transient client statuses as provider internal", "[provider-error]") {
  const std::vector<std::string> tags = {classifyTag({.message = "HTTP 408", .status = 408}),
                                        classifyTag({.message = "HTTP 409", .status = 409})};
  REQUIRE(tags == std::vector<std::string>{"Provider", "Provider"});
}

TEST_CASE("classifies any remaining 4xx status as an invalid request", "[provider-error]") {
  std::vector<std::string> tags;
  for (const int status : {400, 404, 418, 422, 451}) {
    tags.push_back(classifyTag({.message = "HTTP " + std::to_string(status), .status = status}));
  }
  REQUIRE(tags == std::vector<std::string>(5, "InvalidRequest"));
}

TEST_CASE("classifies 402 as exhausted quota", "[provider-error]") {
  REQUIRE(classifyTag({.message = "Payment Required", .status = 402}) == "QuotaExceeded");
}

TEST_CASE("classifies OpenCode Zen account limits as quota rather than throttling", "[provider-error]") {
  const auto typed = [](const std::string &type, const std::string &message) {
    return Json{{"type", "error"}, {"error", {{"type", type}, {"message", message}}}};
  };
  const auto substituted = [](const std::string &message) {
    return Json{{"error", {{"type", "server_error"}, {"message", "Upstream request failed: " + message}}}};
  };
  const std::vector<std::pair<int, Json>> cases = {
      {429, typed("GoUsageLimitError", "Go usage limit exceeded")},
      {429, typed("BudgetLimitError", "A budget policy for this model has been reached.")},
      {429,
       Json{{"error",
             {{"code", 429},
              {"status", "RESOURCE_EXHAUSTED"},
              {"message", "A budget policy for this model has been reached."},
              {"details",
               {{{"@type", "type.googleapis.com/google.rpc.ErrorInfo"},
                 {"reason", "BudgetLimitError"},
                 {"domain", "opencode.ai"},
                 {"metadata", {{"coverage", "models"}, {"resetsAt", "2026-11-01T00:00:00.000Z"}}}}}}}}}},
      {429, typed("FreeUsageLimitError", "Rate limit exceeded. Please try again later.")},
      {402, typed("CreditLimitExceeded", "Credit limit exceeded.")},
      {402, substituted("Insufficient account funds")},
      {402, substituted("Account invoice is overdue")},
      {429, substituted("Account budget exceeded")},
  };

  std::vector<std::string> tags;
  for (const auto &[status, body] : cases) {
    tags.push_back(classifyTag(
        {.message = body["error"]["message"].get<std::string>(), .status = status, .rawBody = body.dump()}));
  }
  REQUIRE(tags == std::vector<std::string>(8, "QuotaExceeded"));
}

TEST_CASE("classifies Z.ai plan and balance limits as quota rather than throttling", "[provider-error]") {
  const auto zai = [](const std::string &code, const std::string &message) {
    return Json{{"error", {{"code", code}, {"message", message}}}};
  };
  std::vector<Json> cases = {
      zai("1113", "Insufficient balance or no resource package. Please recharge."),
      zai("1308", "Usage limit reached for 5 hours. Your limit will reset at 2026-10-01 00:00:00"),
      zai("1309",
          "Your GLM Coding Plan package has expired and is temporarily unavailable. You can resume using it after renewing the subscription on the official website."),
      zai("1310", "Weekly/Monthly Limit Exhausted. Your limit will reset at 2026-10-01 00:00:00"),
      zai("1311", "Your current subscription plan does not yet include access to glm-5"),
      zai("1314", "Your enterprise package has expired. Please contact your enterprise administrator."),
      // Z.ai's Anthropic-compatible endpoint wraps the code and request ID into the message.
      Json{{"type", "error"},
           {"error",
            {{"type", "rate_limit_error"},
             {"code", "1309"},
             {"message",
              "[1309][Your GLM Coding Plan package has expired and is temporarily unavailable. You can resume using it after renewing the subscription on the official website.][20260929132151e73af01340d54b58]"}}}},
  };

  for (const auto &body : cases) {
    REQUIRE(classifyTag(
                {.message = body["error"]["message"].get<std::string>(), .status = 429, .rawBody = body.dump()}) ==
            "QuotaExceeded");
  }
}

TEST_CASE("classifies Z.ai prompt length rejections as context overflow", "[provider-error]") {
  const std::vector<Json> cases = {
      Json{{"error", {{"code", "1261"}, {"message", "Prompt 超长"}}}},
      Json{{"error", {{"code", "1261"}, {"message", "Prompt too long"}}}},
      Json{{"type", "error"},
           {"error",
            {{"type", "invalid_request_error"}, {"code", "1261"}, {"message", "[1261][Prompt too long][2026092913]"}}}},
  };
  for (const auto &body : cases) {
    REQUIRE(classifyTag(
                {.message = body["error"]["message"].get<std::string>(), .status = 400, .rawBody = body.dump()}) ==
            "ContextOverflow");
  }
}

TEST_CASE("classifies Z.ai sensitive content rejections as content policy", "[provider-error]") {
  const std::string message =
      "System detected potentially unsafe or sensitive content in input or generation. Please avoid using prompts that may generate sensitive content. Thank you for your cooperation.";
  REQUIRE(classifyTag({.message = message,
                       .status = 400,
                       .rawBody = Json{{"error", {{"code", "1301"}, {"message", message}}}}.dump()}) ==
          "ContentFilter");
}

TEST_CASE("keeps Z.ai throttling and overload retryable", "[provider-error]") {
  const std::vector<Json> bodies = {
      Json{{"error", {{"code", "1302"}, {"message", "Rate limit reached for requests"}}}},
      Json{{"error",
            {{"code", "1305"},
             {"message", "The service may be temporarily overloaded, please try again later"}}}},
  };
  std::vector<std::string> tags;
  for (const auto &body : bodies) {
    tags.push_back(classifyTag(
        {.message = body["error"]["message"].get<std::string>(), .status = 429, .rawBody = body.dump()}));
  }
  REQUIRE(tags == std::vector<std::string>{"RateLimit", "RateLimit"});
}

TEST_CASE("classifies Bedrock throttling as a retryable rate limit, not context overflow",
          "[provider-error]") {
  const std::vector<std::string> bodies = {
      R"({"message":"Too many tokens, please wait before trying again."})",
      R"({"message":"Too many tokens per day, please wait before trying again."})",
  };
  for (const auto &body : bodies) {
    const auto reason = pe::classifyProviderFailure(
        {.message = pe::providerErrorMessage(body).value_or(""), .status = 429, .rawBody = body});
    const auto error = errorOf(reason);
    REQUIRE(tagOf(reason) == "RateLimit");
    REQUIRE(error.isRetryable());
  }
  REQUIRE(!pe::isContextOverflowMessage("Too many tokens, please wait before trying again."));
  REQUIRE(!pe::isContextOverflowMessage("Too many tokens per day, please wait before trying again."));
  // Plain overflow phrasing without the throttle cue still compacts.
  REQUIRE(pe::isContextOverflowMessage("Too many tokens"));
}

TEST_CASE("classifies 429 throttles as retryable rate limits, not context overflow",
          "[provider-error]") {
  const std::vector<std::string> bodies = {
      R"({"message":"Tokens per minute limit exceeded - too many tokens processed.","type":"too_many_tokens_error","param":"quota","code":"token_quota_exceeded"})",
      R"({"message":"Token limit reached: too many tokens per minute for this model."})",
      R"({"error":{"message":"User 10s request rate limit exhausted (3 of 3).","type":"rate_limit_exceeded","code":null}})",
  };
  for (const auto &body : bodies) {
    auto input = failure(pe::providerErrorMessage(body).value_or(""), 429, body);
    input.retryAfterMs = 4000;
    const auto error = errorOf(pe::classifyProviderFailure(input));
    REQUIRE(tagOf(error.reason) == "RateLimit");
    REQUIRE(ais::retryAfterMs(error.reason) == 4000);
    REQUIRE(error.isRetryable());
  }
}

TEST_CASE("does not infer context overflow from known throttling exceptions", "[provider-error]") {
  std::vector<pe::ProviderFailure> cases = {
      {.message = "", .status = 429, .data = Json{{"code", "ThrottlingException"}}},
      {.message = "", .status = 429, .rawBody = R"({"__type":"com.amazonaws.bedrock#ThrottlingException"})"},
      {.message = "", .rawBody = R"({"exception":{"type":"throttlingException"}})"},
      {.message = "",
       .status = 429,
       .http = http("https://bedrock.test/model/example/converse-stream", 429,
                    {{"x-amzn-errortype", "ThrottlingException:http://internal.amazon.com/coral/"}})},
  };
  for (auto &input : cases) {
    for (const char *message : {"Token limit exceeded", "Too many tokens, please try again later"}) {
      input.message = message;
      const auto error = errorOf(pe::classifyProviderFailure(input));
      REQUIRE(tagOf(error.reason) == "RateLimit");
      REQUIRE(error.isRetryable());
    }
  }
  pe::ProviderFailure validation;
  validation.message = "prompt is too long";
  validation.status = 400;
  validation.data = Json{{"code", "ValidationException"}};
  REQUIRE(tagOf(pe::classifyProviderFailure(validation)) == "ContextOverflow");
}

TEST_CASE("does not let substituted server codes make a 4xx retryable", "[provider-error]") {
  const Json openai = {{"error",
                        {{"type", "server_error"},
                         {"message", "Upstream request failed: Model is unavailable."}}}};
  const Json anthropic = {{"type", "error"},
                          {"error",
                           {{"type", "api_error"},
                            {"message", "Upstream request failed: Model is unavailable."}}}};
  const std::vector<std::string> tags = {
      classifyTag({.message = openai["error"]["message"].get<std::string>(),
                   .status = 400,
                   .rawBody = openai.dump()}),
      classifyTag({.message = anthropic["error"]["message"].get<std::string>(),
                   .status = 400,
                   .rawBody = anthropic.dump()}),
  };
  REQUIRE(tags == std::vector<std::string>{"InvalidRequest", "InvalidRequest"});
  // Without a contradicting status the same codes still mark provider trouble.
  REQUIRE(classifyTag({.message = openai["error"]["message"].get<std::string>(), .rawBody = openai.dump()}) ==
          "Provider");
  REQUIRE(classifyTag(
              {.message = openai["error"]["message"].get<std::string>(), .status = 200, .rawBody = openai.dump()}) ==
          "Provider");
}

TEST_CASE("classifies nested provider codes when a top-level code is also present", "[provider-error]") {
  const std::vector<std::string> tags = {
      classifyTag({.message = R"({"code":"bad_request","error":{"code":"usage_not_included"}})"}),
      classifyTag({.message = R"({"code":"bad_request","error":{"code":"server_error"}})"}),
      classifyTag({.message = R"({"code":"bad_request","error":{"type":"invalid_request_error"}})"}),
  };
  REQUIRE(tags == std::vector<std::string>{"QuotaExceeded", "Provider", "InvalidRequest"});
}

TEST_CASE("leaves unrecognized failures unclassified for the retry default", "[provider-error]") {
  REQUIRE(classifyTag({.message = R"({"error":{"message":"no_kv_space"}})"}) == "Provider");
  REQUIRE(classifyTag({.message = R"({"type":"error","error":{"code":123}})"}) == "Provider");
  REQUIRE(classifyTag({.message = "not-json"}) == "Provider");
  REQUIRE(classifyTag({.message = "network error"}) == "Provider");
}
