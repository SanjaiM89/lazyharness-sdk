#include "protocol/groups/generate.hpp"

namespace lazycode::protocol::groups {

namespace {

std::vector<std::string> errors() {
  return {"InvalidRequestError",         "ProviderNotFoundError",     "ModelNotFoundError",
          "UnsupportedModelError",      "ProviderRequestError",      "ServiceUnavailableError",
          "LocationNotFoundError"};
}

}  // namespace

Group makeGenerateGroup() {
  Group group{"server.generate", "generate", "Experimental one-shot generation routes.", {}};
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/generate/text",
      .operationId = "experimental.generate.text",
      .summary = "Generate text",
      .description = "Run one stateless model generation using the server's base configuration and return the "
                     "assistant text. Uses the base configuration's default model when none is specified.",
      .tags = {"generate"},
      .requestBody = "{ prompt: string, model?: Model.Ref }",
      .success = "GenerateTextResponse",
      .errors = errors(),
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/generate",
      .operationId = "experimental.generate.textLegacy",
      .summary = "Generate text (deprecated path)",
      .description = "Deprecated alias of POST /api/experimental/generate/text.",
      .tags = {"generate"},
      .requestBody = "{ prompt: string, model?: Model.Ref }",
      .success = "GenerateTextResponse",
      .errors = errors(),
      .extensions = Json{{"deprecated", true}},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/generate/image",
      .operationId = "experimental.generate.image",
      .summary = "Generate images",
      .description = "Generate or edit images with an image model using the server's base configuration and "
                     "return them as base64. Stateless: nothing is stored.",
      .tags = {"generate"},
      .requestBody = "Generate.ImageRequest",
      .success = "GenerateImageResponse",
      .errors = errors(),
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/generate/speech",
      .operationId = "experimental.generate.speech",
      .summary = "Generate speech",
      .description = "Speak text with a speech model using the server's base configuration and stream the "
                     "audio back as the provider makes it, with the format's media type, such as audio/mpeg "
                     "for mp3. Stateless: nothing is stored.",
      .tags = {"generate"},
      .requestBody = "Generate.SpeechRequest",
      .success = "Uint8Array",
      .successContentType = "audio/*",
      .errors = errors(),
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/generate/transcription",
      .operationId = "experimental.generate.transcription",
      .summary = "Transcribe audio",
      .description = "Transcribe base64 audio, such as audio/wav, audio/mpeg or audio/webm, with a "
                     "transcription model or an audio-capable chat model using the server's base "
                     "configuration and return the text. Dedicated transcription models also accept "
                     "timestamps; chat-based models do not. Optional images are accepted by audio-capable chat "
                     "models that also support image input. Stateless: nothing is stored. Experimental: may "
                     "change without compatibility guarantees.",
      .tags = {"generate"},
      .requestBody = "Generate.TranscriptionRequest",
      .success = "GenerateTranscriptionResponse",
      .errors = errors(),
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/generate/video",
      .operationId = "experimental.generate.video.create",
      .summary = "Create a video generation",
      .description = "Submit a video job to a video model using the server's base configuration and return "
                     "its ID once the provider accepted it. The server polls the job and stores the finished "
                     "videos as blobs; read the job with GET /api/experimental/generate/video/:id and the "
                     "video with GET /api/experimental/blob/:blobID/content. Experimental: may change without "
                     "compatibility guarantees.",
      .tags = {"generate"},
      .requestBody = "Generate.VideoRequest",
      .success = "GenerateVideoCreateResponse",
      .errors = errors(),
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/generate/video/:id",
      .operationId = "experimental.generate.video.get",
      .summary = "Read a video generation",
      .description = "Read a video job: running, completed with its videos' blobs, or error with a reason. "
                     "Jobs survive a server restart, which resumes polling running ones. A job is not found "
                     "24 hours after it finished, or once none of its blobs remain. Experimental: may change "
                     "without compatibility guarantees.",
      .tags = {"generate"},
      .params = {{"id", "Generate.VideoID"}},
      .success = "GenerateVideoGetResponse",
      .errors = {"VideoNotFoundError", "LocationNotFoundError"},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/generate/decisions",
      .operationId = "experimental.generate.decisions",
      .summary = "Generate decisions",
      .description = "Ask a decision model typed predicate, choice and score questions about the input and "
                     "return one probability-bearing answer per question, in question order. Stateless: "
                     "nothing is stored.",
      .tags = {"generate"},
      .requestBody = "Generate.DecisionRequest",
      .success = "GenerateDecisionsResponse",
      .errors = errors(),
  });
  return group;
}

}  // namespace lazycode::protocol::groups
