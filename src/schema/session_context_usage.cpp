#include "schema/session_context_usage.hpp"

#include "schema/session_id.hpp"
#include "schema/session_message.hpp"

namespace lazycode::schema::session_context_usage {

std::string_view toString(BucketID value) {
  switch (value) {
    case BucketID::codemode: return "codemode";
    case BucketID::files: return "files";
    case BucketID::shell: return "shell";
    case BucketID::agents: return "agents";
    case BucketID::media: return "media";
    case BucketID::compaction: return "compaction";
    case BucketID::notices: return "notices";
    case BucketID::skills: return "skills";
    case BucketID::agents_global: return "agents_global";
    case BucketID::agents_local: return "agents_local";
    case BucketID::mcp: return "mcp";
    case BucketID::cm_catalog: return "cm_catalog";
    case BucketID::baseline: return "baseline";
    case BucketID::reasoning: return "reasoning";
    case BucketID::chat: return "chat";
  }
  return "chat";
}

std::string_view toString(PromptSource value) { return value == PromptSource::live ? "live" : "estimated"; }

std::string_view toString(ItemRefKind value) {
  switch (value) {
    case ItemRefKind::system: return "system";
    case ItemRefKind::tools: return "tools";
    case ItemRefKind::instruction: return "instruction";
    case ItemRefKind::message: return "message";
    case ItemRefKind::part: return "part";
    case ItemRefKind::compaction: return "compaction";
  }
  return "system";
}

std::string_view toString(RawSlot value) {
  switch (value) {
    case RawSlot::system: return "system";
    case RawSlot::tools: return "tools";
    case RawSlot::messages: return "messages";
  }
  return "messages";
}

std::string_view toString(RawRole value) {
  switch (value) {
    case RawRole::system: return "system";
    case RawRole::tools: return "tools";
    case RawRole::user: return "user";
    case RawRole::assistant: return "assistant";
    case RawRole::tool: return "tool";
  }
  return "user";
}

}  // namespace lazycode::schema::session_context_usage

namespace lazycode::schema {
namespace usage = session_context_usage;

namespace {

int64_t requiredCount(ObjectDecoder &fields, const char *key) {
  const int64_t value = fields.required<int64_t>(key);
  if (value < 0) fields.fail(key, "expected a non-negative integer");
  return value;
}

std::optional<int64_t> optionalCount(ObjectDecoder &fields, const char *key) {
  const auto value = fields.optional<int64_t>(key);
  if (value && *value < 0) fields.fail(key, "expected a non-negative integer");
  return value;
}

void requireSessionID(ObjectDecoder &fields, const std::string &value) {
  if (!session_id::isValid(value)) fields.fail("sessionID", "expected a ses session id");
}

}  // namespace

usage::BucketID Codec<usage::BucketID>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "codemode") return usage::BucketID::codemode;
  if (text == "files") return usage::BucketID::files;
  if (text == "shell") return usage::BucketID::shell;
  if (text == "agents") return usage::BucketID::agents;
  if (text == "media") return usage::BucketID::media;
  if (text == "compaction") return usage::BucketID::compaction;
  if (text == "notices") return usage::BucketID::notices;
  if (text == "skills") return usage::BucketID::skills;
  if (text == "agents_global") return usage::BucketID::agents_global;
  if (text == "agents_local") return usage::BucketID::agents_local;
  if (text == "mcp") return usage::BucketID::mcp;
  if (text == "cm_catalog") return usage::BucketID::cm_catalog;
  if (text == "baseline") return usage::BucketID::baseline;
  if (text == "reasoning") return usage::BucketID::reasoning;
  if (text == "chat") return usage::BucketID::chat;
  detail::mismatch("a bucket id", value);
}

Json Codec<usage::BucketID>::encode(usage::BucketID value) { return std::string(usage::toString(value)); }

usage::Window Codec<usage::Window>::decode(const Json &value) {
  ObjectDecoder fields(value);
  usage::Window out;
  out.measured = requiredCount(fields, "measured");
  out.limit = requiredCount(fields, "limit");
  out.compactionTrigger = optionalCount(fields, "compactionTrigger");
  out.reserve = optionalCount(fields, "reserve");
  out.lastOutput = requiredCount(fields, "lastOutput");
  out.lastReasoning = requiredCount(fields, "lastReasoning");
  out.model = fields.optional<model::Ref>("model");
  return out;
}

Json Codec<usage::Window>::encode(const usage::Window &value) {
  Json out = Json::object();
  out["measured"] = value.measured;
  out["limit"] = value.limit;
  put(out, "compactionTrigger", value.compactionTrigger);
  put(out, "reserve", value.reserve);
  out["lastOutput"] = value.lastOutput;
  out["lastReasoning"] = value.lastReasoning;
  if (value.model) out["model"] = encodeValue(*value.model);
  return out;
}

usage::CacheTokens Codec<usage::CacheTokens>::decode(const Json &value) {
  ObjectDecoder fields(value);
  usage::CacheTokens out;
  out.input = requiredCount(fields, "input");
  out.cacheRead = requiredCount(fields, "cacheRead");
  out.cacheWrite = requiredCount(fields, "cacheWrite");
  return out;
}

Json Codec<usage::CacheTokens>::encode(const usage::CacheTokens &value) {
  return Json{{"input", value.input}, {"cacheRead", value.cacheRead}, {"cacheWrite", value.cacheWrite}};
}

usage::Cache Codec<usage::Cache>::decode(const Json &value) {
  ObjectDecoder fields(value);
  usage::Cache out;
  out.last = fields.required<usage::CacheTokens>("last");
  out.session = fields.required<usage::CacheTokens>("session");
  out.misses = requiredCount(fields, "misses");
  return out;
}

Json Codec<usage::Cache>::encode(const usage::Cache &value) {
  return Json{{"last", encodeValue(value.last)}, {"session", encodeValue(value.session)}, {"misses", value.misses}};
}

usage::MediaDim Codec<usage::MediaDim>::decode(const Json &value) {
  ObjectDecoder fields(value);
  usage::MediaDim out;
  out.width = requiredCount(fields, "width");
  out.height = requiredCount(fields, "height");
  out.mime = fields.required<std::string>("mime");
  return out;
}

Json Codec<usage::MediaDim>::encode(const usage::MediaDim &value) {
  return Json{{"width", value.width}, {"height", value.height}, {"mime", value.mime}};
}

usage::Media Codec<usage::Media>::decode(const Json &value) {
  ObjectDecoder fields(value);
  usage::Media out;
  out.count = requiredCount(fields, "count");
  out.bytes = requiredCount(fields, "bytes");
  out.dims = fields.optional<std::vector<usage::MediaDim>>("dims");
  return out;
}

Json Codec<usage::Media>::encode(const usage::Media &value) {
  Json out = Json::object();
  out["count"] = value.count;
  out["bytes"] = value.bytes;
  put(out, "dims", value.dims);
  return out;
}

usage::PromptSource Codec<usage::PromptSource>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "live") return usage::PromptSource::live;
  if (text == "estimated") return usage::PromptSource::estimated;
  detail::mismatch("a prompt source", value);
}

Json Codec<usage::PromptSource>::encode(usage::PromptSource value) { return std::string(usage::toString(value)); }

usage::PromptPart Codec<usage::PromptPart>::decode(const Json &value) {
  ObjectDecoder fields(value);
  usage::PromptPart out;
  out.label = fields.required<std::string>("label");
  out.source = fields.required<std::string>("source");
  out.chars = requiredCount(fields, "chars");
  out.tokens = requiredCount(fields, "tokens");
  out.text = fields.optional<std::string>("text");
  return out;
}

Json Codec<usage::PromptPart>::encode(const usage::PromptPart &value) {
  Json out = Json::object();
  out["label"] = value.label;
  out["source"] = value.source;
  out["chars"] = value.chars;
  out["tokens"] = value.tokens;
  put(out, "text", value.text);
  return out;
}

usage::Prompt Codec<usage::Prompt>::decode(const Json &value) {
  ObjectDecoder fields(value);
  usage::Prompt out;
  out.source = fields.required<usage::PromptSource>("source");
  out.system = fields.required<std::vector<usage::PromptPart>>("system");
  out.tools = fields.required<std::vector<usage::PromptPart>>("tools");
  return out;
}

Json Codec<usage::Prompt>::encode(const usage::Prompt &value) {
  return Json{{"source", usage::toString(value.source)},
              {"system", encodeValue(value.system)},
              {"tools", encodeValue(value.tools)}};
}

usage::ItemRefKind Codec<usage::ItemRefKind>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "system") return usage::ItemRefKind::system;
  if (text == "tools") return usage::ItemRefKind::tools;
  if (text == "instruction") return usage::ItemRefKind::instruction;
  if (text == "message") return usage::ItemRefKind::message;
  if (text == "part") return usage::ItemRefKind::part;
  if (text == "compaction") return usage::ItemRefKind::compaction;
  detail::mismatch("an item ref kind", value);
}

Json Codec<usage::ItemRefKind>::encode(usage::ItemRefKind value) { return std::string(usage::toString(value)); }

usage::ItemRef Codec<usage::ItemRef>::decode(const Json &value) {
  ObjectDecoder fields(value);
  usage::ItemRef out;
  out.kind = fields.required<usage::ItemRefKind>("kind");
  out.source = fields.optional<std::string>("source");
  out.messageID = fields.optional<std::string>("messageID");
  if (out.messageID && !session_message::isValidID(*out.messageID))
    fields.fail("messageID", "expected a msg_ message id");
  out.partID = fields.optional<std::string>("partID");
  out.index = optionalCount(fields, "index");
  out.name = fields.optional<std::string>("name");
  out.toolName = fields.optional<std::string>("toolName");
  return out;
}

Json Codec<usage::ItemRef>::encode(const usage::ItemRef &value) {
  Json out = Json::object();
  out["kind"] = usage::toString(value.kind);
  put(out, "source", value.source);
  put(out, "messageID", value.messageID);
  put(out, "partID", value.partID);
  put(out, "index", value.index);
  put(out, "name", value.name);
  put(out, "toolName", value.toolName);
  return out;
}

usage::BucketItem Codec<usage::BucketItem>::decode(const Json &value) {
  ObjectDecoder fields(value);
  usage::BucketItem out;
  out.id = fields.required<std::string>("id");
  out.label = fields.required<std::string>("label");
  out.tokens = requiredCount(fields, "tokens");
  out.chars = requiredCount(fields, "chars");
  out.ref = fields.optional<usage::ItemRef>("ref");
  out.inTok = optionalCount(fields, "inTok");
  out.outTok = optionalCount(fields, "outTok");
  return out;
}

Json Codec<usage::BucketItem>::encode(const usage::BucketItem &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["label"] = value.label;
  out["tokens"] = value.tokens;
  out["chars"] = value.chars;
  put(out, "ref", value.ref);
  put(out, "inTok", value.inTok);
  put(out, "outTok", value.outTok);
  return out;
}

usage::Bucket Codec<usage::Bucket>::decode(const Json &value) {
  ObjectDecoder fields(value);
  usage::Bucket out;
  out.id = fields.required<usage::BucketID>("id");
  out.tokens = requiredCount(fields, "tokens");
  out.count = requiredCount(fields, "count");
  out.items = fields.required<std::vector<usage::BucketItem>>("items");
  out.inTok = optionalCount(fields, "inTok");
  out.outTok = optionalCount(fields, "outTok");
  return out;
}

Json Codec<usage::Bucket>::encode(const usage::Bucket &value) {
  Json out = Json::object();
  out["id"] = usage::toString(value.id);
  out["tokens"] = value.tokens;
  out["count"] = value.count;
  out["items"] = encodeValue(value.items);
  put(out, "inTok", value.inTok);
  put(out, "outTok", value.outTok);
  return out;
}

usage::Step Codec<usage::Step>::decode(const Json &value) {
  ObjectDecoder fields(value);
  usage::Step out;
  out.seq = requiredCount(fields, "seq");
  out.messageID = fields.required<std::string>("messageID");
  if (!session_message::isValidID(out.messageID)) fields.fail("messageID", "expected a msg_ message id");
  out.prompt = requiredCount(fields, "prompt");
  out.input = requiredCount(fields, "input");
  out.output = requiredCount(fields, "output");
  out.reasoning = requiredCount(fields, "reasoning");
  out.cacheRead = requiredCount(fields, "cacheRead");
  out.cacheWrite = requiredCount(fields, "cacheWrite");
  out.delta = fields.required<int64_t>("delta");
  out.primary = fields.optional<usage::BucketID>("primary");
  out.label = fields.required<std::string>("label");
  return out;
}

Json Codec<usage::Step>::encode(const usage::Step &value) {
  Json out = Json::object();
  out["seq"] = value.seq;
  out["messageID"] = value.messageID;
  out["prompt"] = value.prompt;
  out["input"] = value.input;
  out["output"] = value.output;
  out["reasoning"] = value.reasoning;
  out["cacheRead"] = value.cacheRead;
  out["cacheWrite"] = value.cacheWrite;
  out["delta"] = value.delta;
  put(out, "primary", value.primary);
  out["label"] = value.label;
  return out;
}

usage::Info Codec<usage::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  usage::Info out;
  out.sessionID = fields.required<std::string>("sessionID");
  requireSessionID(fields, out.sessionID);
  out.throughSeq = requiredCount(fields, "throughSeq");
  out.compacted = fields.required<bool>("compacted");
  out.compactionCount = requiredCount(fields, "compactionCount");
  out.estimatedTotal = requiredCount(fields, "estimatedTotal");
  out.window = fields.required<usage::Window>("window");
  out.cache = fields.required<usage::Cache>("cache");
  out.media = fields.required<usage::Media>("media");
  out.prompt = fields.required<usage::Prompt>("prompt");
  out.buckets = fields.required<std::vector<usage::Bucket>>("buckets");
  out.steps = fields.required<std::vector<usage::Step>>("steps");
  return out;
}

Json Codec<usage::Info>::encode(const usage::Info &value) {
  Json out = Json::object();
  out["sessionID"] = value.sessionID;
  out["throughSeq"] = value.throughSeq;
  out["compacted"] = value.compacted;
  out["compactionCount"] = value.compactionCount;
  out["estimatedTotal"] = value.estimatedTotal;
  out["window"] = encodeValue(value.window);
  out["cache"] = encodeValue(value.cache);
  out["media"] = encodeValue(value.media);
  out["prompt"] = encodeValue(value.prompt);
  out["buckets"] = encodeValue(value.buckets);
  out["steps"] = encodeValue(value.steps);
  return out;
}

usage::RawSlot Codec<usage::RawSlot>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "system") return usage::RawSlot::system;
  if (text == "tools") return usage::RawSlot::tools;
  if (text == "messages") return usage::RawSlot::messages;
  detail::mismatch("a raw slot", value);
}

Json Codec<usage::RawSlot>::encode(usage::RawSlot value) { return std::string(usage::toString(value)); }

usage::RawRole Codec<usage::RawRole>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "system") return usage::RawRole::system;
  if (text == "tools") return usage::RawRole::tools;
  if (text == "user") return usage::RawRole::user;
  if (text == "assistant") return usage::RawRole::assistant;
  if (text == "tool") return usage::RawRole::tool;
  detail::mismatch("a raw role", value);
}

Json Codec<usage::RawRole>::encode(usage::RawRole value) { return std::string(usage::toString(value)); }

usage::RawPart Codec<usage::RawPart>::decode(const Json &value) {
  ObjectDecoder fields(value);
  usage::RawPart out;
  out.index = requiredCount(fields, "index");
  out.slot = fields.required<usage::RawSlot>("slot");
  out.wire = fields.required<std::string>("wire");
  out.role = fields.required<usage::RawRole>("role");
  out.category = fields.required<usage::BucketID>("category");
  out.title = fields.required<std::string>("title");
  out.chars = requiredCount(fields, "chars");
  out.tokens = requiredCount(fields, "tokens");
  out.offsetTokens = requiredCount(fields, "offsetTokens");
  out.meta = fields.optional<std::string>("meta");
  out.ref = fields.optional<usage::ItemRef>("ref");
  out.text = fields.optional<std::string>("text");
  return out;
}

Json Codec<usage::RawPart>::encode(const usage::RawPart &value) {
  Json out = Json::object();
  out["index"] = value.index;
  out["slot"] = usage::toString(value.slot);
  out["wire"] = value.wire;
  out["role"] = usage::toString(value.role);
  out["category"] = usage::toString(value.category);
  out["title"] = value.title;
  out["chars"] = value.chars;
  out["tokens"] = value.tokens;
  out["offsetTokens"] = value.offsetTokens;
  put(out, "meta", value.meta);
  put(out, "ref", value.ref);
  put(out, "text", value.text);
  return out;
}

usage::RawInfo Codec<usage::RawInfo>::decode(const Json &value) {
  ObjectDecoder fields(value);
  usage::RawInfo out;
  out.sessionID = fields.required<std::string>("sessionID");
  requireSessionID(fields, out.sessionID);
  out.throughSeq = requiredCount(fields, "throughSeq");
  out.source = fields.required<usage::PromptSource>("source");
  out.model = fields.optional<model::Ref>("model");
  out.measuredPrompt = requiredCount(fields, "measuredPrompt");
  out.parts = fields.required<std::vector<usage::RawPart>>("parts");
  return out;
}

Json Codec<usage::RawInfo>::encode(const usage::RawInfo &value) {
  Json out = Json::object();
  out["sessionID"] = value.sessionID;
  out["throughSeq"] = value.throughSeq;
  out["source"] = usage::toString(value.source);
  if (value.model) out["model"] = encodeValue(*value.model);
  out["measuredPrompt"] = value.measuredPrompt;
  out["parts"] = encodeValue(value.parts);
  return out;
}

}  // namespace lazycode::schema
