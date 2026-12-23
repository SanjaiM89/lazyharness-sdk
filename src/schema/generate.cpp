#include "schema/generate.hpp"

#include <cctype>

#include "schema/identifier.hpp"
#include "schema/prompt.hpp"

namespace lazycode::schema::generate {
namespace {

bool isAspectSide(std::string_view value) {
  if (value.empty()) return false;
  bool dot = false;
  bool digitBefore = false;
  bool digitAfter = true;
  for (size_t index = 0; index < value.size(); ++index) {
    const char letter = value[index];
    if (letter == '.') {
      if (dot) return false;
      dot = true;
      digitAfter = false;
      continue;
    }
    if (letter < '0' || letter > '9') return false;
    if (!dot) digitBefore = true;
    if (dot) digitAfter = true;
  }
  return digitBefore && digitAfter;
}

bool isHexLower(char letter) { return (letter >= '0' && letter <= '9') || (letter >= 'a' && letter <= 'f'); }

bool isBase62(char letter) {
  return (letter >= '0' && letter <= '9') || (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z');
}

}  // namespace

bool isValidImageAspect(std::string_view value) {
  const size_t colon = value.find(':');
  if (colon == std::string_view::npos || value.find(':', colon + 1) != std::string_view::npos) return false;
  return isAspectSide(value.substr(0, colon)) && isAspectSide(value.substr(colon + 1));
}

bool isValidVideoID(std::string_view value) {
  if (!value.starts_with("video_") || value.size() != 6 + 12 + 14) return false;
  for (size_t index = 6; index < 18; ++index) {
    if (!isHexLower(value[index])) return false;
  }
  for (size_t index = 18; index < value.size(); ++index) {
    if (!isBase62(value[index])) return false;
  }
  return true;
}

VideoID createVideoID() { return "video_" + identifier::descending(); }

bool isValidVideoAspect(std::string_view value) { return value == "auto" || isValidImageAspect(value); }

std::string_view toString(VideoErrorReason value) {
  switch (value) {
    case VideoErrorReason::failed: return "failed";
    case VideoErrorReason::cancelled: return "cancelled";
    case VideoErrorReason::expired: return "expired";
    case VideoErrorReason::unknown: return "unknown";
  }
  return "unknown";
}

}  // namespace lazycode::schema::generate

namespace lazycode::schema {
namespace gen = generate;

namespace {

gen::File decodeFileFields(ObjectDecoder &fields) {
  gen::File out;
  out.data = fields.required<std::string>("data");
  if (!prompt::isValidBase64(out.data)) fields.fail("data", "expected standard base64");
  out.mime = fields.required<std::string>("mime");
  out.name = fields.optional<std::string>("name");
  return out;
}

void encodeFileFields(Json &out, const std::string &data, const std::string &mime,
                      const std::optional<std::string> &name) {
  out["data"] = data;
  out["mime"] = mime;
  put(out, "name", name);
}

bool startsWithImageMime(std::string_view mime) {
  if (mime.size() < 6) return false;
  std::string prefix;
  prefix.reserve(6);
  for (size_t index = 0; index < 6; ++index)
    prefix.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(mime[index]))));
  return prefix == "image/";
}

std::optional<int64_t> optionalPositive(ObjectDecoder &fields, const char *key) {
  const auto value = fields.optional<int64_t>(key);
  if (value && *value <= 0) fields.fail(key, "expected a positive integer");
  return value;
}

double requiredProbability(ObjectDecoder &fields, const char *key) {
  const double value = fields.required<double>(key);
  if (value < 0 || value > 1) fields.fail(key, "expected a number between 0 and 1");
  return value;
}

void requireVideoID(ObjectDecoder &fields, const std::string &value) {
  if (!gen::isValidVideoID(value)) fields.fail("id", "expected a video id");
}

gen::DecisionPart decodeDecisionPart(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "text") return gen::DecisionTextPart{fields.required<std::string>("text")};
  if (type == "json") return gen::DecisionJsonPart{fields.required<Json>("value")};
  if (type == "file") return gen::DecisionFilePart{decodeFileFields(fields)};
  fields.fail("type", "unknown decision part");
}

Json encodeDecisionPart(const gen::DecisionPart &value) {
  return std::visit(
      [](const auto &part) {
        using T = std::decay_t<decltype(part)>;
        Json out = Json::object();
        if constexpr (std::is_same_v<T, gen::DecisionTextPart>) {
          out["type"] = "text";
          out["text"] = part.text;
        } else if constexpr (std::is_same_v<T, gen::DecisionJsonPart>) {
          out["type"] = "json";
          out["value"] = part.value;
        } else {
          out["type"] = "file";
          encodeFileFields(out, part.file.data, part.file.mime, part.file.name);
        }
        return out;
      },
      value);
}

gen::DecisionQuestion decodeDecisionQuestion(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "predicate") {
    gen::PredicateQuestion out;
    out.name = fields.required<std::string>("name");
    out.instructions = fields.required<std::string>("instructions");
    if (fields.has("criteria")) {
      ObjectDecoder criteriaFields(fields.value().at("criteria"), "criteria");
      gen::PredicateCriteria criteria;
      criteria.true_ = criteriaFields.optional<std::string>("true");
      criteria.false_ = criteriaFields.optional<std::string>("false");
      out.criteria = criteria;
    }
    return out;
  }
  if (type == "choice") {
    gen::ChoiceQuestion out;
    out.name = fields.required<std::string>("name");
    out.instructions = fields.required<std::string>("instructions");
    out.choices = fields.required<std::vector<gen::ChoiceOption>>("choices");
    if (out.choices.empty()) fields.fail("choices", "expected at least one choice");
    return out;
  }
  if (type == "score") {
    gen::ScoreQuestion out;
    out.name = fields.required<std::string>("name");
    out.instructions = fields.required<std::string>("instructions");
    out.levels = fields.required<std::vector<gen::ScoreLevel>>("levels");
    if (out.levels.empty()) fields.fail("levels", "expected at least one level");
    return out;
  }
  fields.fail("type", "unknown decision question");
}

Json encodeDecisionQuestion(const gen::DecisionQuestion &value) {
  return std::visit(
      [](const auto &question) {
        using T = std::decay_t<decltype(question)>;
        Json out = Json::object();
        out["name"] = question.name;
        out["instructions"] = question.instructions;
        if constexpr (std::is_same_v<T, gen::PredicateQuestion>) {
          out["type"] = "predicate";
          if (question.criteria) {
            Json criteria = Json::object();
            put(criteria, "true", question.criteria->true_);
            put(criteria, "false", question.criteria->false_);
            out["criteria"] = std::move(criteria);
          }
        } else if constexpr (std::is_same_v<T, gen::ChoiceQuestion>) {
          out["type"] = "choice";
          out["choices"] = encodeValue(question.choices);
        } else {
          out["type"] = "score";
          out["levels"] = encodeValue(question.levels);
        }
        return out;
      },
      value);
}

gen::DecisionAnswer decodeDecisionAnswer(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "predicate") {
    gen::PredicateAnswer out;
    out.name = fields.required<std::string>("name");
    out.probability = requiredProbability(fields, "probability");
    return out;
  }
  if (type == "choice") {
    gen::ChoiceAnswer out;
    out.name = fields.required<std::string>("name");
    out.choice = fields.required<gen::ChoiceValue>("choice");
    out.probabilities = fields.required<std::vector<gen::ChoiceProbability>>("probabilities");
    out.confidence = requiredProbability(fields, "confidence");
    return out;
  }
  if (type == "score") {
    gen::ScoreAnswer out;
    out.name = fields.required<std::string>("name");
    out.score = fields.required<double>("score");
    out.probabilities = fields.required<std::vector<gen::ScoreProbability>>("probabilities");
    out.confidence = requiredProbability(fields, "confidence");
    return out;
  }
  if (type == "error") {
    gen::ErrorAnswer out;
    out.name = fields.required<std::string>("name");
    out.reason = fields.required<std::string>("reason");
    out.message = fields.optional<std::string>("message");
    return out;
  }
  fields.fail("type", "unknown decision answer");
}

Json encodeDecisionAnswer(const gen::DecisionAnswer &value) {
  return std::visit(
      [](const auto &answer) {
        using T = std::decay_t<decltype(answer)>;
        Json out = Json::object();
        out["name"] = answer.name;
        if constexpr (std::is_same_v<T, gen::PredicateAnswer>) {
          out["type"] = "predicate";
          out["probability"] = answer.probability;
        } else if constexpr (std::is_same_v<T, gen::ChoiceAnswer>) {
          out["type"] = "choice";
          out["choice"] = encodeValue(answer.choice);
          out["probabilities"] = encodeValue(answer.probabilities);
          out["confidence"] = answer.confidence;
        } else if constexpr (std::is_same_v<T, gen::ScoreAnswer>) {
          out["type"] = "score";
          out["score"] = answer.score;
          out["probabilities"] = encodeValue(answer.probabilities);
          out["confidence"] = answer.confidence;
        } else {
          out["type"] = "error";
          out["reason"] = answer.reason;
          put(out, "message", answer.message);
        }
        return out;
      },
      value);
}

}  // namespace

gen::File Codec<gen::File>::decode(const Json &value) {
  ObjectDecoder fields(value);
  return decodeFileFields(fields);
}

Json Codec<gen::File>::encode(const gen::File &value) {
  Json out = Json::object();
  encodeFileFields(out, value.data, value.mime, value.name);
  return out;
}

gen::ImageFile Codec<gen::ImageFile>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const gen::File file = decodeFileFields(fields);
  if (!startsWithImageMime(file.mime)) fields.fail("mime", "expected an image mime type");
  return gen::ImageFile{file.data, file.mime, file.name};
}

Json Codec<gen::ImageFile>::encode(const gen::ImageFile &value) {
  Json out = Json::object();
  encodeFileFields(out, value.data, value.mime, value.name);
  return out;
}

gen::Usage Codec<gen::Usage>::decode(const Json &value) {
  ObjectDecoder fields(value);
  gen::Usage out;
  out.input = fields.optional<double>("input");
  out.output = fields.optional<double>("output");
  return out;
}

Json Codec<gen::Usage>::encode(const gen::Usage &value) {
  Json out = Json::object();
  put(out, "input", value.input);
  put(out, "output", value.output);
  return out;
}

gen::ImageRequest Codec<gen::ImageRequest>::decode(const Json &value) {
  ObjectDecoder fields(value);
  gen::ImageRequest out;
  out.model = fields.required<model::Ref>("model");
  out.prompt = fields.required<std::string>("prompt");
  out.images = fields.optional<std::vector<gen::File>>("images");
  out.n = optionalPositive(fields, "n");
  out.aspect = fields.optional<std::string>("aspect");
  if (out.aspect && !gen::isValidImageAspect(*out.aspect)) fields.fail("aspect", "expected an aspect ratio");
  out.resolution = fields.optional<std::string>("resolution");
  return out;
}

Json Codec<gen::ImageRequest>::encode(const gen::ImageRequest &value) {
  Json out = Json::object();
  out["model"] = encodeValue(value.model);
  out["prompt"] = value.prompt;
  put(out, "images", value.images);
  put(out, "n", value.n);
  put(out, "aspect", value.aspect);
  put(out, "resolution", value.resolution);
  return out;
}

gen::ImageOutput Codec<gen::ImageOutput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type != "image") fields.fail("type", "expected \"image\"");
  const gen::File file = decodeFileFields(fields);
  return gen::ImageOutput{file.data, file.mime, file.name};
}

Json Codec<gen::ImageOutput>::encode(const gen::ImageOutput &value) {
  Json out = Json::object();
  out["type"] = "image";
  encodeFileFields(out, value.data, value.mime, value.name);
  return out;
}

gen::ImageResult Codec<gen::ImageResult>::decode(const Json &value) {
  ObjectDecoder fields(value);
  gen::ImageResult out;
  out.images = fields.required<std::vector<gen::ImageOutput>>("images");
  out.cost = fields.optional<money::USD>("cost");
  out.tokens = fields.optional<gen::Usage>("tokens");
  out.native = fields.optional<gen::Native>("native");
  out.warnings = fields.optional<std::vector<std::string>>("warnings");
  return out;
}

Json Codec<gen::ImageResult>::encode(const gen::ImageResult &value) {
  Json out = Json::object();
  out["images"] = encodeValue(value.images);
  put(out, "cost", value.cost);
  put(out, "tokens", value.tokens);
  put(out, "native", value.native);
  put(out, "warnings", value.warnings);
  return out;
}

gen::VideoRequest Codec<gen::VideoRequest>::decode(const Json &value) {
  ObjectDecoder fields(value);
  gen::VideoRequest out;
  out.model = fields.required<model::Ref>("model");
  out.prompt = fields.required<std::string>("prompt");
  out.start = fields.optional<gen::ImageFile>("start");
  out.end = fields.optional<gen::ImageFile>("end");
  out.references = fields.optional<std::vector<gen::File>>("references");
  out.duration = optionalPositive(fields, "duration");
  out.aspect = fields.optional<std::string>("aspect");
  if (out.aspect && !gen::isValidVideoAspect(*out.aspect)) fields.fail("aspect", "expected an aspect ratio or \"auto\"");
  out.resolution = fields.optional<std::string>("resolution");
  out.sound = fields.optional<bool>("sound");
  return out;
}

Json Codec<gen::VideoRequest>::encode(const gen::VideoRequest &value) {
  Json out = Json::object();
  out["model"] = encodeValue(value.model);
  out["prompt"] = value.prompt;
  put(out, "start", value.start);
  put(out, "end", value.end);
  put(out, "references", value.references);
  put(out, "duration", value.duration);
  put(out, "aspect", value.aspect);
  put(out, "resolution", value.resolution);
  put(out, "sound", value.sound);
  return out;
}

gen::VideoErrorReason Codec<gen::VideoErrorReason>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "failed") return gen::VideoErrorReason::failed;
  if (text == "cancelled") return gen::VideoErrorReason::cancelled;
  if (text == "expired") return gen::VideoErrorReason::expired;
  if (text == "unknown") return gen::VideoErrorReason::unknown;
  detail::mismatch("a video error reason", value);
}

Json Codec<gen::VideoErrorReason>::encode(gen::VideoErrorReason value) { return std::string(gen::toString(value)); }

gen::VideoJob Codec<gen::VideoJob>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string status = fields.required<std::string>("status");
  if (status == "running") {
    gen::VideoRunning out;
    out.id = fields.required<std::string>("id");
    requireVideoID(fields, out.id);
    return out;
  }
  if (status == "completed") {
    gen::VideoCompleted out;
    out.id = fields.required<std::string>("id");
    requireVideoID(fields, out.id);
    out.blobs = fields.required<std::vector<blob_store::Info>>("blobs");
    return out;
  }
  if (status == "error") {
    gen::VideoError out;
    out.id = fields.required<std::string>("id");
    requireVideoID(fields, out.id);
    out.error = fields.required<std::string>("error");
    out.reason = fields.required<gen::VideoErrorReason>("reason");
    return out;
  }
  fields.fail("status", "unknown video job status");
}

Json Codec<gen::VideoJob>::encode(const gen::VideoJob &value) {
  return std::visit(
      [](const auto &job) {
        using T = std::decay_t<decltype(job)>;
        Json out = Json::object();
        out["id"] = job.id;
        if constexpr (std::is_same_v<T, gen::VideoRunning>) {
          out["status"] = "running";
        } else if constexpr (std::is_same_v<T, gen::VideoCompleted>) {
          out["status"] = "completed";
          out["blobs"] = encodeValue(job.blobs);
        } else {
          out["status"] = "error";
          out["error"] = job.error;
          out["reason"] = gen::toString(job.reason);
        }
        return out;
      },
      value);
}

gen::TranscriptionRequest Codec<gen::TranscriptionRequest>::decode(const Json &value) {
  ObjectDecoder fields(value);
  gen::TranscriptionRequest out;
  out.model = fields.required<model::Ref>("model");
  out.audio = fields.required<gen::File>("audio");
  out.images = fields.optional<std::vector<gen::ImageFile>>("images");
  out.language = fields.optional<std::string>("language");
  out.prompt = fields.optional<std::string>("prompt");
  out.timestamps = fields.optional<std::string>("timestamps");
  if (out.timestamps && *out.timestamps != "segment" && *out.timestamps != "word")
    fields.fail("timestamps", "expected \"segment\" or \"word\"");
  return out;
}

Json Codec<gen::TranscriptionRequest>::encode(const gen::TranscriptionRequest &value) {
  Json out = Json::object();
  out["model"] = encodeValue(value.model);
  out["audio"] = encodeValue(value.audio);
  put(out, "images", value.images);
  put(out, "language", value.language);
  put(out, "prompt", value.prompt);
  put(out, "timestamps", value.timestamps);
  return out;
}

gen::TranscriptionTiming Codec<gen::TranscriptionTiming>::decode(const Json &value) {
  ObjectDecoder fields(value);
  gen::TranscriptionTiming out;
  out.text = fields.required<std::string>("text");
  out.startSeconds = fields.required<double>("startSeconds");
  out.endSeconds = fields.required<double>("endSeconds");
  return out;
}

Json Codec<gen::TranscriptionTiming>::encode(const gen::TranscriptionTiming &value) {
  return Json{{"text", value.text}, {"startSeconds", value.startSeconds}, {"endSeconds", value.endSeconds}};
}

gen::TranscriptionResult Codec<gen::TranscriptionResult>::decode(const Json &value) {
  ObjectDecoder fields(value);
  gen::TranscriptionResult out;
  out.text = fields.required<std::string>("text");
  out.language = fields.optional<std::string>("language");
  out.duration = fields.optional<double>("duration");
  out.segments = fields.optional<std::vector<gen::TranscriptionTiming>>("segments");
  out.words = fields.optional<std::vector<gen::TranscriptionTiming>>("words");
  out.cost = fields.optional<money::USD>("cost");
  out.tokens = fields.optional<gen::Usage>("tokens");
  out.native = fields.optional<gen::Native>("native");
  return out;
}

Json Codec<gen::TranscriptionResult>::encode(const gen::TranscriptionResult &value) {
  Json out = Json::object();
  out["text"] = value.text;
  put(out, "language", value.language);
  put(out, "duration", value.duration);
  put(out, "segments", value.segments);
  put(out, "words", value.words);
  put(out, "cost", value.cost);
  put(out, "tokens", value.tokens);
  put(out, "native", value.native);
  return out;
}

gen::SpeechRequest Codec<gen::SpeechRequest>::decode(const Json &value) {
  ObjectDecoder fields(value);
  gen::SpeechRequest out;
  out.model = fields.required<model::Ref>("model");
  out.text = fields.required<std::string>("text");
  if (out.text.empty()) fields.fail("text", "expected a non-empty string");
  out.voice = fields.optional<std::string>("voice");
  out.format = fields.optional<std::string>("format");
  out.speed = fields.optional<double>("speed");
  if (out.speed && *out.speed <= 0) fields.fail("speed", "expected a number greater than 0");
  out.language = fields.optional<std::string>("language");
  out.instructions = fields.optional<std::string>("instructions");
  return out;
}

Json Codec<gen::SpeechRequest>::encode(const gen::SpeechRequest &value) {
  Json out = Json::object();
  out["model"] = encodeValue(value.model);
  out["text"] = value.text;
  put(out, "voice", value.voice);
  put(out, "format", value.format);
  put(out, "speed", value.speed);
  put(out, "language", value.language);
  put(out, "instructions", value.instructions);
  return out;
}

gen::DecisionPart Codec<gen::DecisionPart>::decode(const Json &value) { return decodeDecisionPart(value); }

Json Codec<gen::DecisionPart>::encode(const gen::DecisionPart &value) { return encodeDecisionPart(value); }

gen::DecisionQuestion Codec<gen::DecisionQuestion>::decode(const Json &value) { return decodeDecisionQuestion(value); }

Json Codec<gen::DecisionQuestion>::encode(const gen::DecisionQuestion &value) { return encodeDecisionQuestion(value); }

gen::DecisionRequest Codec<gen::DecisionRequest>::decode(const Json &value) {
  ObjectDecoder fields(value);
  gen::DecisionRequest out;
  out.model = fields.required<model::Ref>("model");
  out.input = fields.required<std::vector<gen::DecisionPart>>("input");
  out.questions = fields.required<std::vector<gen::DecisionQuestion>>("questions");
  if (out.questions.empty()) fields.fail("questions", "expected at least one question");
  return out;
}

Json Codec<gen::DecisionRequest>::encode(const gen::DecisionRequest &value) {
  Json out = Json::object();
  out["model"] = encodeValue(value.model);
  out["input"] = encodeValue(value.input);
  out["questions"] = encodeValue(value.questions);
  return out;
}

gen::DecisionAnswer Codec<gen::DecisionAnswer>::decode(const Json &value) { return decodeDecisionAnswer(value); }

Json Codec<gen::DecisionAnswer>::encode(const gen::DecisionAnswer &value) { return encodeDecisionAnswer(value); }

gen::DecisionResult Codec<gen::DecisionResult>::decode(const Json &value) {
  ObjectDecoder fields(value);
  gen::DecisionResult out;
  out.answers = fields.required<std::vector<gen::DecisionAnswer>>("answers");
  out.cost = fields.optional<money::USD>("cost");
  out.tokens = fields.optional<gen::Usage>("tokens");
  out.native = fields.optional<gen::Native>("native");
  return out;
}

Json Codec<gen::DecisionResult>::encode(const gen::DecisionResult &value) {
  Json out = Json::object();
  out["answers"] = encodeValue(value.answers);
  put(out, "cost", value.cost);
  put(out, "tokens", value.tokens);
  put(out, "native", value.native);
  return out;
}

}  // namespace lazycode::schema

namespace lazycode::schema {

gen::ChoiceOption Codec<gen::ChoiceOption>::decode(const Json &value) {
  ObjectDecoder fields(value);
  gen::ChoiceOption out;
  out.value = fields.required<gen::ChoiceValue>("value");
  out.description = fields.optional<std::string>("description");
  return out;
}

Json Codec<gen::ChoiceOption>::encode(const gen::ChoiceOption &value) {
  Json out = Json::object();
  out["value"] = encodeValue(value.value);
  put(out, "description", value.description);
  return out;
}

gen::ScoreLevel Codec<gen::ScoreLevel>::decode(const Json &value) {
  ObjectDecoder fields(value);
  gen::ScoreLevel out;
  out.label = fields.required<std::string>("label");
  out.description = fields.optional<std::string>("description");
  return out;
}

Json Codec<gen::ScoreLevel>::encode(const gen::ScoreLevel &value) {
  Json out = Json::object();
  out["label"] = value.label;
  put(out, "description", value.description);
  return out;
}

gen::ChoiceProbability Codec<gen::ChoiceProbability>::decode(const Json &value) {
  ObjectDecoder fields(value);
  gen::ChoiceProbability out;
  out.value = fields.required<gen::ChoiceValue>("value");
  const double probability = fields.required<double>("probability");
  if (probability < 0 || probability > 1) fields.fail("probability", "expected a number between 0 and 1");
  out.probability = probability;
  return out;
}

Json Codec<gen::ChoiceProbability>::encode(const gen::ChoiceProbability &value) {
  return Json{{"value", encodeValue(value.value)}, {"probability", value.probability}};
}

gen::ScoreProbability Codec<gen::ScoreProbability>::decode(const Json &value) {
  ObjectDecoder fields(value);
  gen::ScoreProbability out;
  out.value = fields.required<int64_t>("value");
  out.label = fields.required<std::string>("label");
  const double probability = fields.required<double>("probability");
  if (probability < 0 || probability > 1) fields.fail("probability", "expected a number between 0 and 1");
  out.probability = probability;
  return out;
}

Json Codec<gen::ScoreProbability>::encode(const gen::ScoreProbability &value) {
  return Json{{"value", value.value}, {"label", value.label}, {"probability", value.probability}};
}

}  // namespace lazycode::schema
