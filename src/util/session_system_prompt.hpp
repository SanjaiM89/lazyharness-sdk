#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace lazycode::util::session_system_prompt {

inline constexpr std::string_view PARALLEL_TOOLS_LINE =
    "- Run independent tool calls in parallel. They run at the same time, so they can't depend on each other.";

inline constexpr std::string_view CODEMODE_PARALLEL_LINE =
    "- In Code Mode, every call is a full model turn, so don't spend one on a single read, search, or shell command. Batch everything a decision needs into one script: run independent calls concurrently with `Promise.allSettled` (one failure won't cancel the rest), and run dependent steps sequentially in the same script. Start a new call only when the next step depends on inspecting the result first:\n"
    "  ```js\n"
    "  const [first, second] = await Promise.allSettled([readOneThing(), searchAnother()])\n"
    "  ```";

std::string make(const std::vector<std::string> &tools);
std::string render(std::string_view prompt, const std::vector<std::string> &tools);

}  // namespace lazycode::util::session_system_prompt
