#include "ai/context_usage_classify.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <string_view>

#include "util/js_text.hpp"
#include "util/record.hpp"

namespace lazycode::ai::context_usage_classify {
namespace {

const Json *field(const Json *object, std::string_view key) {
  if (object == nullptr || !object->is_object()) return nullptr;
  const auto it = object->find(std::string(key));
  if (it == object->end()) return nullptr;
  return &*it;
}

const Json *metadataField(const std::optional<schema::session_message::Metadata> &metadata,
                          std::string_view key) {
  if (!metadata.has_value()) return nullptr;
  const auto it = metadata->find(std::string(key));
  if (it == metadata->end()) return nullptr;
  return &it->second;
}

std::string textOf(const Json *value) {
  if (value == nullptr || !value->is_string()) return {};
  return value->get<std::string>();
}

std::string lowerAscii(std::string value) {
  for (char &ch : value)
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  return value;
}

std::string norm(std::string value) {
  for (char &ch : value)
    if (ch == '\\') ch = '/';
  while (!value.empty() && value.back() == '/') value.pop_back();
  return lowerAscii(std::move(value));
}

int64_t jsRound(double value) { return static_cast<int64_t>(std::floor(value + 0.5)); }

bool isJsWhitespace(char16_t code) {
  switch (code) {
    case 0x0009:
    case 0x000a:
    case 0x000b:
    case 0x000c:
    case 0x000d:
    case 0x0020:
    case 0x00a0:
    case 0x1680:
    case 0x2028:
    case 0x2029:
    case 0x202f:
    case 0x205f:
    case 0x3000:
    case 0xfeff:
      return true;
    default:
      return code >= 0x2000 && code <= 0x200a;
  }
}

// Equivalent to s.replace(/\s+/g, " ").trim().slice(0, max) with JS string
// whitespace and UTF-16 slicing semantics.
std::string compact(const std::string &source, size_t max = 48) {
  const std::u16string input = util::utf8ToUtf16(source);
  std::u16string out;
  out.reserve(input.size());
  bool pendingSpace = false;
  for (char16_t code : input) {
    if (isJsWhitespace(code)) {
      if (!out.empty()) pendingSpace = true;
      continue;
    }
    if (pendingSpace) {
      out.push_back(u' ');
      pendingSpace = false;
    }
    out.push_back(code);
  }
  return util::jsSlice(util::utf16ToUtf8(out), 0, static_cast<int64_t>(max));
}

bool inFileInner(const std::string &name) {
  static const std::set<std::string> tools = {"read", "edit", "write", "grep", "glob", "ls"};
  return tools.count(name) != 0;
}

bool inFileDirect(const std::string &name) { return inFileInner(name) || name == "list"; }

bool inShellTools(const std::string &name) {
  static const std::set<std::string> tools = {"shell", "bash"};
  return tools.count(name) != 0;
}

std::vector<std::string> splitInstructions(const std::string &text) {
  static constexpr std::string_view separator = "\n\n";
  static constexpr std::string_view marker = "Instructions from: ";
  std::vector<std::string> blocks;
  size_t start = 0;
  while (true) {
    size_t found = std::string::npos;
    for (size_t index = text.find(separator, start); index != std::string::npos;
         index = text.find(separator, index + 1)) {
      if (text.compare(index + separator.size(), marker.size(), marker) == 0) {
        found = index;
        break;
      }
    }
    if (found == std::string::npos) break;
    blocks.push_back(text.substr(start, found - start));
    start = found + separator.size();
  }
  blocks.push_back(text.substr(start));
  return blocks;
}

}  // namespace

int64_t estimateTokens(int64_t chars, double cpt) {
  if (chars <= 0) return 0;
  return jsRound(static_cast<double>(chars) / cpt);
}

double promptCharsPerToken(const std::string &source) {
  if (source == "core/codemode" || source.starts_with("tool/") || source.starts_with("api/")) return 3.5;
  return 4.0;
}

bool isGlobalAgentsPath(const std::string &rawPath, const GlobalPaths &paths) {
  const std::string n = norm(rawPath);
  const std::string cfg = norm(paths.config);
  if (!cfg.empty() && n.starts_with(cfg + "/")) return true;
  const std::string home = norm(paths.home);
  return !home.empty() && n.starts_with(home + "/.");
}

BucketID bucketForSource(const std::string &key) {
  if (key == "core/codemode" || key == "core/codemode-agents") return BucketID::cm_catalog;
  if (key == "core/mcp-guidance") return BucketID::mcp;
  if (key == "core/skill-guidance") return BucketID::skills;
  if (key == "core/instructions" || key == "core/cwd-instructions") return BucketID::agents_local;
  return BucketID::baseline;
}

ToolClassification classifyToolCall(const std::string &name, const Json &input, const Json &metadata) {
  const Json *inp = util::isRecord(input) ? &input : nullptr;
  if (name == "execute") {
    const Json *callsField = field(&metadata, "toolCalls");
    std::vector<const Json *> calls;
    if (callsField != nullptr && callsField->is_array()) {
      for (const Json &call : *callsField) calls.push_back(&call);
    }
    std::set<std::string> kinds;
    std::string path;
    std::string cmd;
    std::string tool;
    for (const Json *call : calls) {
      if (!util::isRecord(*call)) continue;
      const std::string inner = textOf(field(call, "tool"));
      if (tool.empty() && !inner.empty()) tool = inner;
      const Json *ciField = field(call, "input");
      const Json *ci = ciField != nullptr && util::isRecord(*ciField) ? ciField : nullptr;
      if (path.empty()) path = textOf(field(ci, "path"));
      if (cmd.empty()) cmd = textOf(field(ci, "command"));
      kinds.insert(inFileInner(inner) ? "files" : inShellTools(inner) ? "shell" : "other");
    }
    if (kinds.size() == 1 && kinds.count("files") != 0)
      return ToolClassification{BucketID::files, path.empty() ? "execute" : path, false};
    if (kinds.size() == 1 && kinds.count("shell") != 0) {
      const std::string label = compact(cmd);
      return ToolClassification{BucketID::shell, label.empty() ? "shell" : label, false};
    }
    return ToolClassification{BucketID::codemode, tool.empty() ? "execute" : "execute (" + tool + ")", true};
  }
  if (name == "skill") {
    const std::string id = textOf(field(inp, "id"));
    return ToolClassification{BucketID::skills, id.empty() ? "skill" : id, false};
  }
  if (name == "subagent" || name == "task") {
    const std::string description = compact(textOf(field(inp, "description")));
    return ToolClassification{BucketID::agents, description.empty() ? name : description, false};
  }
  if (inFileDirect(name)) {
    std::string label = textOf(field(inp, "path"));
    if (label.empty()) label = textOf(field(inp, "filePath"));
    if (label.empty()) label = textOf(field(inp, "pattern"));
    return ToolClassification{BucketID::files, label.empty() ? name : label, false};
  }
  if (inShellTools(name)) {
    const std::string label = compact(textOf(field(inp, "command")));
    return ToolClassification{BucketID::shell, label.empty() ? "shell" : label, false};
  }
  return ToolClassification{BucketID::codemode, name, true};
}

std::vector<Classification> classifySynthetic(const schema::session_message::Synthetic &message,
                                              const GlobalPaths &paths) {
  const Json *instruction = metadataField(message.base.metadata, "instruction");
  if (instruction != nullptr && !util::isRecord(*instruction)) instruction = nullptr;
  std::vector<std::string> files;
  const Json *pathsField = field(instruction, "paths");
  if (pathsField != nullptr && pathsField->is_array()) {
    for (const Json &entry : *pathsField) {
      if (!entry.is_string()) continue;
      std::string path = entry.get<std::string>();
      if (!path.empty()) files.push_back(std::move(path));
    }
  }
  if (!files.empty()) {
    std::vector<std::string> blocks;
    if (files.size() > 1) {
      blocks = splitInstructions(message.text);
    } else {
      blocks.push_back(message.text);
    }
    const size_t textLength = util::jsLength(message.text);
    const int64_t share =
        std::max<int64_t>(1, jsRound(static_cast<double>(textLength) / static_cast<double>(files.size())));
    std::vector<Classification> out;
    out.reserve(files.size());
    for (size_t index = 0; index < files.size(); index++) {
      const BucketID cat =
          isGlobalAgentsPath(files[index], paths) ? BucketID::agents_global : BucketID::agents_local;
      const int64_t chars =
          blocks.size() == files.size() ? static_cast<int64_t>(util::jsLength(blocks[index])) : share;
      out.push_back(Classification{cat, files[index], chars, std::max<int64_t>(1, estimateTokens(chars))});
    }
    return out;
  }
  const std::string src = textOf(metadataField(message.base.metadata, "source"));
  BucketID cat = BucketID::notices;
  bool hit = false;
  double cpt = 4.0;
  if (src == "subagent") {
    cat = BucketID::agents;
    cpt = 4.0;
    hit = true;
  } else if (src == "codemode") {
    cat = BucketID::codemode;
    cpt = 3.5;
    hit = true;
  } else if (src == "shell") {
    cat = BucketID::shell;
    cpt = 3.5;
    hit = true;
  }
  std::string label;
  if (message.description.has_value() && !message.description->empty()) {
    label = *message.description;
  } else if (hit) {
    label = src;
  } else if (!src.empty()) {
    label = src + " notice";
  } else {
    label = "notice";
  }
  const int64_t chars = static_cast<int64_t>(util::jsLength(message.text));
  return {Classification{cat, label, chars, estimateTokens(chars, cpt)}};
}

std::vector<SystemUpdateRoute> routeSystemUpdate(const schema::session_message::System &message) {
  if (message.text.empty()) return {};
  std::string source;
  const Json *raw = metadataField(message.base.metadata, "instructionSources");
  if (raw != nullptr && raw->is_array()) {
    for (const Json &entry : *raw) {
      if (entry.is_string()) {
        const std::string value = entry.get<std::string>();
        if (!value.empty()) {
          source = value;
          break;
        }
      }
    }
  }
  const BucketID cat = source.empty() ? BucketID::notices : bucketForSource(source);
  const int64_t chars = static_cast<int64_t>(util::jsLength(message.text));
  return {SystemUpdateRoute{source, cat, chars,
                            std::max<int64_t>(1, estimateTokens(chars, promptCharsPerToken(source)))}};
}

}  // namespace lazycode::ai::context_usage_classify
