#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace lazycode::util {

enum class ArtifactKind {
  image,
  svg,
  audio,
  video,
  pdf,
  html,
  markdown,
  mermaid,
  table,
  font,
  document,
  spreadsheet,
  presentation,
  text,
};

std::string_view toString(ArtifactKind kind);
std::optional<std::string> artifactMime(std::string_view path);
ArtifactKind artifactKind(std::string_view path);

}  // namespace lazycode::util
