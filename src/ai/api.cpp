#include "ai/api.hpp"

#include <array>

namespace lazycode::ai::api {
namespace {

struct KindName {
  Kind kind;
  std::string_view name;
};

constexpr std::array<KindName, 7> KINDS{{
    {Kind::language, "language"},
    {Kind::image, "image"},
    {Kind::speech, "speech"},
    {Kind::transcription, "transcription"},
    {Kind::video, "video"},
    {Kind::decision, "decision"},
    {Kind::embedding, "embedding"},
}};

}  // namespace

std::string_view toString(Kind kind) {
  for (const auto &entry : KINDS) {
    if (entry.kind == kind) return entry.name;
  }
  return "language";
}

std::optional<Kind> kindFromString(std::string_view value) {
  for (const auto &entry : KINDS) {
    if (entry.name == value) return entry.kind;
  }
  return std::nullopt;
}

}  // namespace lazycode::ai::api
