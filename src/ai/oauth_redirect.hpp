#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ai/route/endpoint.hpp"
#include "util/result.hpp"

namespace lazycode::ai::oauth_redirect {

using Params = std::vector<std::pair<std::string, std::string>>;

// Result of parsing a pasted redirect URL. A provider error produces a
// successful value with `error` set and no URL/code; a usable redirect sets
// `url` and `code`.
struct Pasted {
  std::optional<route::endpoint::URL> url;
  Params params;
  std::optional<std::string> error;
  std::optional<std::string> code;
};

// Reads the redirect URL a user pasted. Paste validation failures (invalid
// URL, wrong state, missing code) return errors; a provider `error` or
// `error_description` in a valid redirect is returned as an `error` value.
Result<Pasted, std::string> pasted(std::string_view text, const std::string &state);

// Callback adapter for the sign-in's pending submission. A paste failure is
// returned without settling the callback; a provider error settles through
// `failed`; a code settles through `received`.
struct Submission {
  std::string state;
  std::function<void(const std::string &code, const Params &params, const route::endpoint::URL &url)> received;
  std::function<void(const std::string &message)> failed;
};

Result<void, std::string> submit(const Submission &input, std::string_view text);

}  // namespace lazycode::ai::oauth_redirect
