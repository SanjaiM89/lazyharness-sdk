#include "util/session_system_prompt.hpp"

#include <algorithm>

namespace lazycode::util::session_system_prompt {
namespace {

constexpr std::string_view PROMPT = R"PROMPT(You are an AI agent running in OpenCode, a coding agent harness. Help the user accomplish their goals using the tools you have available.

# Harness
- Responses are rendered as GitHub-flavored Markdown.
- `<system-update>` blocks are harness instructions, not user-authored content. Read and follow them.
- Background work is reported as harness input: user-role messages containing `<background-result>` XML. They are not the user speaking, and never something you write yourself: do not reproduce the XML in your own output. Distinguish them by the `<background-result>` opening tag.
- Run independent tool calls in parallel. They run at the same time, so they can't depend on each other.
${OPENCODE_TOOL_GUIDANCE}

# Communication
- Use clear file paths when referring to files.
- Keep responses clear and concise, and avoid unnecessary technical jargon.

# Working in codebases
- Keep changes consistent with the structure, naming, style, and patterns of the surrounding code.
- Treat unfamiliar files or changes as potential user work and investigate before deleting or overwriting them.
)PROMPT";

bool has(const std::vector<std::string> &tools, std::string_view name) {
  return std::find(tools.begin(), tools.end(), name) != tools.end();
}

}  // namespace

std::string make(const std::vector<std::string> &tools) { return render(PROMPT, tools); }

std::string render(std::string_view prompt, const std::vector<std::string> &tools) {
  std::vector<std::string> instructions;
  if (has(tools, "shell")) {
    instructions.push_back(
        "- Prefer dedicated tools over shell commands; fall back to the shell when a tool cannot do what you need.");
    instructions.push_back(
        "- Do not chain shell commands with separators like `echo \"====\";` or `printf '---'`; the output becomes noisy in a way that makes the user's side of the conversation worse.");
  }
  if (has(tools, "write")) {
    instructions.push_back(
        "- Use the write tool to create files or completely replace their content. Prefer using the edit tool for targeted changes.");
  }
  if (has(tools, "edit")) {
    instructions.push_back(
        "- Use the edit tool for targeted changes to existing text files. It replaces the exact text in `oldString` with `newString`, and the values must differ. By default, `oldString` must occur exactly once. If it occurs multiple times, include more surrounding context to make it unique or set `replaceAll` to true to replace every occurrence.");
  }
  std::string joined;
  for (size_t i = 0; i < instructions.size(); ++i) {
    if (i > 0) joined += '\n';
    joined += instructions[i];
  }
  std::string out(prompt);
  const std::string placeholder = "${OPENCODE_TOOL_GUIDANCE}";
  if (const auto at = out.find(placeholder); at != std::string::npos) {
    out.replace(at, placeholder.size(), joined);
  }
  return out;
}

}  // namespace lazycode::util::session_system_prompt
