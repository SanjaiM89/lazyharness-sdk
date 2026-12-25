#pragma once

#include <set>
#include <string>
#include <vector>

#include "ai/schema/errors.hpp"
#include "ai/schema/messages.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

// Bedrock Converse accepts image `format` as the file extension, audio/video
// formats by MIME, and `source.bytes` as canonical base64 in the JSON wire
// format. Documents also require a unique, sanitized user-facing label.
namespace lazycode::ai::protocols::utils::bedrock_media {

using Json = lazycode::schema::Json;

// Lower one media part into Bedrock Converse content blocks. Documents use
// and extend `documentNames` for request-wide label uniqueness; a renamed
// document is preceded by a text block telling the model the mapping.
lazycode::Result<std::vector<Json>, schema::AIError> lower(const schema::MediaPart &part,
                                                           std::set<std::string> &documentNames);

}  // namespace lazycode::ai::protocols::utils::bedrock_media
