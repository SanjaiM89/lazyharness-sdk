#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "ai/media.hpp"
#include "ai/media_limit.hpp"
#include "ai/schema/messages.hpp"

// Pure media helpers from SessionModelRequest: byte accounting and learned
// inline media bounds.
namespace lazycode::ai::model_request_media {

struct Measure {
  media_limit::MediaCounts counts;
  std::int64_t bytes = 0;

  bool operator==(const Measure &) const = default;
};

// Inline byte budget units for an asset: base64 characters for base64 data,
// padded base64 length for raw bytes, and zero for remote/referenced media.
std::int64_t mediaBytes(const media::Asset &asset);

// Counts sendable media parts per kind and sums their inline byte size.
Measure measureMedia(const std::vector<schema::Message> &messages);

// Keeps the newest media within default and learned budgets, replacing older
// items with a note to read them again.
std::vector<schema::Message> boundMedia(const std::vector<schema::Message> &messages,
                                        const media_limit::Bounds &overrides);
std::vector<schema::Message> boundMedia(const std::vector<schema::Message> &messages);

}  // namespace lazycode::ai::model_request_media
