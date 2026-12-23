#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/model.hpp"

namespace lazycode::schema::session_context_usage {

enum class BucketID {
  codemode,
  files,
  shell,
  agents,
  media,
  compaction,
  notices,
  skills,
  agents_global,
  agents_local,
  mcp,
  cm_catalog,
  baseline,
  reasoning,
  chat
};
std::string_view toString(BucketID value);

struct Window {
  int64_t measured = 0;
  int64_t limit = 0;
  std::optional<int64_t> compactionTrigger;
  std::optional<int64_t> reserve;
  int64_t lastOutput = 0;
  int64_t lastReasoning = 0;
  std::optional<model::Ref> model;

  bool operator==(const Window &) const = default;
};

struct CacheTokens {
  int64_t input = 0;
  int64_t cacheRead = 0;
  int64_t cacheWrite = 0;

  bool operator==(const CacheTokens &) const = default;
};

struct Cache {
  CacheTokens last;
  CacheTokens session;
  int64_t misses = 0;

  bool operator==(const Cache &) const = default;
};

struct MediaDim {
  int64_t width = 0;
  int64_t height = 0;
  std::string mime;

  bool operator==(const MediaDim &) const = default;
};

struct Media {
  int64_t count = 0;
  int64_t bytes = 0;
  std::optional<std::vector<MediaDim>> dims;

  bool operator==(const Media &) const = default;
};

enum class PromptSource { live, estimated };
std::string_view toString(PromptSource value);

struct PromptPart {
  std::string label;
  std::string source;
  int64_t chars = 0;
  int64_t tokens = 0;
  std::optional<std::string> text;

  bool operator==(const PromptPart &) const = default;
};

struct Prompt {
  PromptSource source = PromptSource::live;
  std::vector<PromptPart> system;
  std::vector<PromptPart> tools;

  bool operator==(const Prompt &) const = default;
};

enum class ItemRefKind { system, tools, instruction, message, part, compaction };
std::string_view toString(ItemRefKind value);

struct ItemRef {
  ItemRefKind kind = ItemRefKind::system;
  std::optional<std::string> source;
  std::optional<std::string> messageID;
  std::optional<std::string> partID;
  std::optional<int64_t> index;
  std::optional<std::string> name;
  std::optional<std::string> toolName;

  bool operator==(const ItemRef &) const = default;
};

struct BucketItem {
  std::string id;
  std::string label;
  int64_t tokens = 0;
  int64_t chars = 0;
  std::optional<ItemRef> ref;
  std::optional<int64_t> inTok;
  std::optional<int64_t> outTok;

  bool operator==(const BucketItem &) const = default;
};

struct Bucket {
  BucketID id = BucketID::chat;
  int64_t tokens = 0;
  int64_t count = 0;
  std::vector<BucketItem> items;
  std::optional<int64_t> inTok;
  std::optional<int64_t> outTok;

  bool operator==(const Bucket &) const = default;
};

struct Step {
  int64_t seq = 0;
  std::string messageID;
  int64_t prompt = 0;
  int64_t input = 0;
  int64_t output = 0;
  int64_t reasoning = 0;
  int64_t cacheRead = 0;
  int64_t cacheWrite = 0;
  int64_t delta = 0;
  std::optional<BucketID> primary;
  std::string label;

  bool operator==(const Step &) const = default;
};

struct Info {
  std::string sessionID;
  int64_t throughSeq = 0;
  bool compacted = false;
  int64_t compactionCount = 0;
  int64_t estimatedTotal = 0;
  Window window;
  Cache cache;
  Media media;
  Prompt prompt;
  std::vector<Bucket> buckets;
  std::vector<Step> steps;

  bool operator==(const Info &) const = default;
};

enum class RawSlot { system, tools, messages };
std::string_view toString(RawSlot value);

enum class RawRole { system, tools, user, assistant, tool };
std::string_view toString(RawRole value);

struct RawPart {
  int64_t index = 0;
  RawSlot slot = RawSlot::messages;
  std::string wire;
  RawRole role = RawRole::user;
  BucketID category = BucketID::chat;
  std::string title;
  int64_t chars = 0;
  int64_t tokens = 0;
  int64_t offsetTokens = 0;
  std::optional<std::string> meta;
  std::optional<ItemRef> ref;
  std::optional<std::string> text;

  bool operator==(const RawPart &) const = default;
};

struct RawInfo {
  std::string sessionID;
  int64_t throughSeq = 0;
  PromptSource source = PromptSource::live;
  std::optional<model::Ref> model;
  int64_t measuredPrompt = 0;
  std::vector<RawPart> parts;

  bool operator==(const RawInfo &) const = default;
};

}  // namespace lazycode::schema::session_context_usage

namespace lazycode::schema {

template <>
struct Codec<session_context_usage::BucketID> {
  static session_context_usage::BucketID decode(const Json &value);
  static Json encode(session_context_usage::BucketID value);
};

template <>
struct Codec<session_context_usage::Window> {
  static session_context_usage::Window decode(const Json &value);
  static Json encode(const session_context_usage::Window &value);
};

template <>
struct Codec<session_context_usage::CacheTokens> {
  static session_context_usage::CacheTokens decode(const Json &value);
  static Json encode(const session_context_usage::CacheTokens &value);
};

template <>
struct Codec<session_context_usage::Cache> {
  static session_context_usage::Cache decode(const Json &value);
  static Json encode(const session_context_usage::Cache &value);
};

template <>
struct Codec<session_context_usage::MediaDim> {
  static session_context_usage::MediaDim decode(const Json &value);
  static Json encode(const session_context_usage::MediaDim &value);
};

template <>
struct Codec<session_context_usage::Media> {
  static session_context_usage::Media decode(const Json &value);
  static Json encode(const session_context_usage::Media &value);
};

template <>
struct Codec<session_context_usage::PromptSource> {
  static session_context_usage::PromptSource decode(const Json &value);
  static Json encode(session_context_usage::PromptSource value);
};

template <>
struct Codec<session_context_usage::PromptPart> {
  static session_context_usage::PromptPart decode(const Json &value);
  static Json encode(const session_context_usage::PromptPart &value);
};

template <>
struct Codec<session_context_usage::Prompt> {
  static session_context_usage::Prompt decode(const Json &value);
  static Json encode(const session_context_usage::Prompt &value);
};

template <>
struct Codec<session_context_usage::ItemRefKind> {
  static session_context_usage::ItemRefKind decode(const Json &value);
  static Json encode(session_context_usage::ItemRefKind value);
};

template <>
struct Codec<session_context_usage::ItemRef> {
  static session_context_usage::ItemRef decode(const Json &value);
  static Json encode(const session_context_usage::ItemRef &value);
};

template <>
struct Codec<session_context_usage::BucketItem> {
  static session_context_usage::BucketItem decode(const Json &value);
  static Json encode(const session_context_usage::BucketItem &value);
};

template <>
struct Codec<session_context_usage::Bucket> {
  static session_context_usage::Bucket decode(const Json &value);
  static Json encode(const session_context_usage::Bucket &value);
};

template <>
struct Codec<session_context_usage::Step> {
  static session_context_usage::Step decode(const Json &value);
  static Json encode(const session_context_usage::Step &value);
};

template <>
struct Codec<session_context_usage::Info> {
  static session_context_usage::Info decode(const Json &value);
  static Json encode(const session_context_usage::Info &value);
};

template <>
struct Codec<session_context_usage::RawSlot> {
  static session_context_usage::RawSlot decode(const Json &value);
  static Json encode(session_context_usage::RawSlot value);
};

template <>
struct Codec<session_context_usage::RawRole> {
  static session_context_usage::RawRole decode(const Json &value);
  static Json encode(session_context_usage::RawRole value);
};

template <>
struct Codec<session_context_usage::RawPart> {
  static session_context_usage::RawPart decode(const Json &value);
  static Json encode(const session_context_usage::RawPart &value);
};

template <>
struct Codec<session_context_usage::RawInfo> {
  static session_context_usage::RawInfo decode(const Json &value);
  static Json encode(const session_context_usage::RawInfo &value);
};

}  // namespace lazycode::schema
