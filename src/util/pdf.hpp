#pragma once

#include <string_view>

namespace lazycode::util::pdf {

// Whether the PDF can only be opened with a password. Permissions-only
// encryption (an empty open password) opens without one. A PDF this cannot
// parse is assumed to open.
bool needsPassword(std::string_view bytes);

}  // namespace lazycode::util::pdf
