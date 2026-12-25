#include "ai/tool_model_policy.hpp"

#include <algorithm>
#include <cctype>

namespace lazycode::ai::tool_model_policy {
namespace {

std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  return value;
}

bool usesPatch(const schema::model::Info &model) {
  const std::string id = lower(model.id);
  const std::string modelID = lower(model.modelID);
  const bool gpt = id.find("gpt-") != std::string::npos || modelID.find("gpt-") != std::string::npos;
  const bool oss = id.find("oss") != std::string::npos || modelID.find("oss") != std::string::npos;
  const bool gpt4 = id.find("gpt-4") != std::string::npos || modelID.find("gpt-4") != std::string::npos;
  return gpt && !oss && !gpt4;
}

}  // namespace

ModelTools modelTools(const schema::model::Info *model, bool websearch, bool fullCodeMode) {
  ModelTools tools;
  if (!websearch) tools.hidden.insert("websearch");
  // Code Mode programs search and fetch through shell and their `fetch` global,
  // so these tools only add noise.
  if (fullCodeMode) {
    tools.hidden.insert("glob");
    tools.hidden.insert("grep");
    tools.hidden.insert("webfetch");
  }
  // GPT-5+ edits with patch; every other model edits with edit and write.
  if (model != nullptr) {
    if (usesPatch(*model)) {
      tools.hidden.insert("edit");
      tools.hidden.insert("write");
    } else {
      tools.hidden.insert("patch");
    }
  }
  return tools;
}

}  // namespace lazycode::ai::tool_model_policy
