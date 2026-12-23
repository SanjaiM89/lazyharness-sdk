#pragma once

#include "schema/codec.hpp"
#include "schema/credential.hpp"
#include "util/result.hpp"

namespace lazycode::schema::credential_legacy {

// Stored/imported shapes from before v2.1 kept key form answers in
// `configuration`; decoding folds them into `metadata`, where answers win.

// Decodes a stored or exported credential value of either shape into the
// current credential::Value.
Result<credential::Value, DecodeError> decodeValue(const Json &value);

// Decodes an `auth export` entry of either shape into the current
// credential::Entry.
Result<credential::Entry, DecodeError> decodeEntry(const Json &value);

}  // namespace lazycode::schema::credential_legacy
