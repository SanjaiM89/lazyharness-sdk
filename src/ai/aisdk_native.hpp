#pragma once

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::ai::aisdk_native {

using Json = lazycode::schema::Json;

inline constexpr std::string_view AISDK_PREFIX = "aisdk:";

const std::vector<std::string> &sapAiCorePackages();

bool isAISDK(const std::optional<std::string> &value);
bool isAISDK(const std::string &value);
std::string aisdk(const std::string &value);
std::string packageName(const std::string &value);
std::optional<std::string> packageName(const std::optional<std::string> &value);

// Deep-merges JSON records; an overlay replaces scalars and arrays, and records
// merge recursively.
std::optional<Json> mergeOverlay(const std::optional<Json> &base, const std::optional<Json> &overlay);

// Merges headers case-insensitively, with later entries winning and keeping
// their casing.
std::optional<std::map<std::string, std::string>> mergeHeaders(
    const std::optional<std::map<std::string, std::string>> &base,
    const std::optional<std::map<std::string, std::string>> &overlay);

enum class Shape { responses, completions };

struct Context {
  std::string providerID;
  std::optional<std::string> canonical;
  std::optional<std::string> modelID;
  std::optional<Shape> shape;
  std::optional<Json> settings;
};

std::optional<std::string> native(const std::string &npm, const Context &context);

struct Variant {
  std::string id;
  std::optional<Json> settings;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<Json> body;

  bool operator==(const Variant &) const = default;
};

struct Target {
  std::optional<std::string> package;
  std::optional<Json> settings;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<Json> body;
  std::optional<std::vector<Variant>> variants;

  bool operator==(const Target &) const = default;
};

struct RewriteContext {
  std::string providerID;
  std::optional<std::string> canonical;
  std::optional<std::string> modelID;
  std::optional<Shape> shape;
  std::optional<std::string> specifier;
  std::set<std::string> builtins;
};

// Rewrites an AI SDK package specifier and settings onto a native provider
// package. `target.package` must be set for the specifier to be replaced.
void rewrite(Target &target, const RewriteContext &input);

// AI SDK option names no native package reads, for every model type.
const std::vector<std::string> &sdkSettings();

// Maps AI SDK option names in `native` onto the API's typed option names.
Json nativeOptions(const Json &native, const std::vector<std::string> &typed);

}  // namespace lazycode::ai::aisdk_native
