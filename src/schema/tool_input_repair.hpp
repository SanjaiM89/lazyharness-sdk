#pragma once

#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::tool_input_repair {

inline constexpr int maxDepth = 6;

// The result of a repair pass. C++ values cannot preserve JavaScript
// reference identity, so `changed` reports whether upstream would have
// returned a different object/value reference.
struct Result {
  Json value;
  bool changed = false;

  bool operator==(const Result &) const = default;
};

// Repairs `value` against `schema`, resolving local references under `root`.
// Repairs apply only where the schema unambiguously supports them.
Result repair(const Json &value, const Json &schema, const Json &root, int depth = 0);

// Repairs with the schema itself as the reference root.
Result repair(const Json &value, const Json &schema);

// Models pass `cwd` for shell's `workdir`; renamed unless the call passed
// `workdir` too.
Result renameCwd(const Json &input);

// The subset of a tool registration the input repair hook reads. `inputSchema`
// is the effective schema from `definition(tool, codemode).inputSchema`.
struct Tool {
  std::string id;
  std::string name;
  std::optional<std::string> nameSpace;
  Json inputSchema;
};

std::string normalizedName(const std::string &name);
std::string qualifiedName(const Tool &tool);
std::string toolExpression(const std::string &path);

struct Note {
  std::string called;
  std::string tool;
  std::string expression;
  bool aliased = false;

  bool operator==(const Note &) const = default;
};

struct BeforeEvent {
  std::string tool;
  // When present, upstream skips `tool.list()` for target selection and note
  // creation, but still repairs with this tool's schema.
  std::optional<Tool> info;
  bool codemode = false;
  Json input;
};

struct BeforeResult {
  BeforeEvent event;
  std::optional<Note> note;

  bool operator==(const BeforeResult &) const = default;
};

// Pure execute.before hook: alias selection (`bash`/`Bash` -> `shell`), shell
// cwd rename, object input repair, and note creation for aliased or Code Mode
// calls. Runtime plugin hook registration and the WeakMap note storage are
// supplied by the caller.
BeforeResult before(const BeforeEvent &event, const std::vector<Tool> &tools);

// The `<tool-repair>` note for execute.after, or nullopt when no note applies
// (direct calls to non-aliased tools).
std::optional<std::string> afterNote(const Note &call, bool codemode);

// Builds `event.result.content` with the note first, matching normalizeContent.
// A null `content` pointer models undefined; a null `output` pointer models
// undefined.
Json withNoteContent(const std::string &note, const Json *content, const Json *output);

// ToolFailureWithNote message composition: `${note}\n\n${resolved.message}`.
std::string failureMessage(const std::string &note, const std::string &resolvedMessage);

}  // namespace lazycode::schema::tool_input_repair
