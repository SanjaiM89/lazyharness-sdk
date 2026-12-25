#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "schema/session_context_usage.hpp"
#include "schema/session_message.hpp"

namespace lazycode::ai::context_usage_classify {

using schema::session_context_usage::BucketID;
using Json = nlohmann::json;

struct GlobalPaths {
  std::string home;
  std::string config;
};

struct ToolClassification {
  BucketID cat = BucketID::baseline;
  std::string label;
  bool isCm = false;

  bool operator==(const ToolClassification &) const = default;
};

struct Classification {
  BucketID cat = BucketID::baseline;
  std::string label;
  int64_t chars = 0;
  int64_t est = 0;

  bool operator==(const Classification &) const = default;
};

struct SystemUpdateRoute {
  std::string source;
  BucketID cat = BucketID::baseline;
  int64_t chars = 0;
  int64_t est = 0;

  bool operator==(const SystemUpdateRoute &) const = default;
};

// Estimates tokens from characters (4.0 prose default; 3.5 for dense code,
// schemas, or tool I/O).
int64_t estimateTokens(int64_t chars, double cpt = 4.0);

double promptCharsPerToken(const std::string &source);

bool isGlobalAgentsPath(const std::string &rawPath, const GlobalPaths &paths);

BucketID bucketForSource(const std::string &key);

ToolClassification classifyToolCall(const std::string &name, const Json &input, const Json &metadata);

std::vector<Classification> classifySynthetic(const schema::session_message::Synthetic &message,
                                              const GlobalPaths &paths);

std::vector<SystemUpdateRoute> routeSystemUpdate(const schema::session_message::System &message);

}  // namespace lazycode::ai::context_usage_classify
