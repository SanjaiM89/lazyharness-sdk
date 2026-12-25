#include "ai/oauth_redirect.hpp"

#include <cctype>

namespace lazycode::ai::oauth_redirect {
namespace {

std::string trim(std::string_view value) {
  size_t begin = 0;
  size_t end = value.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(value[begin])) != 0) ++begin;
  while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1])) != 0) --end;
  return std::string(value.substr(begin, end - begin));
}

std::optional<std::string> getParam(const Params &params, const std::string &key) {
  for (const auto &[name, value] : params) {
    if (name == key) return value;
  }
  return std::nullopt;
}

std::optional<std::string> nonEmpty(const std::optional<std::string> &value) {
  if (!value || value->empty()) return std::nullopt;
  return value;
}

}  // namespace

Result<Pasted, std::string> pasted(std::string_view text, const std::string &state) {
  const auto url = route::endpoint::URL::parse(trim(text));
  if (!url) {
    return Result<Pasted, std::string>::err("Paste the full URL from the browser's address bar");
  }
  const Params params = url->searchParams();
  if (getParam(params, "state") != std::optional<std::string>(state)) {
    return Result<Pasted, std::string>::err("This URL belongs to a different sign-in");
  }
  const auto description = nonEmpty(getParam(params, "error_description"));
  const auto error = description ? description : nonEmpty(getParam(params, "error"));
  if (error) {
    return Result<Pasted, std::string>::ok(Pasted{.params = params, .error = error});
  }
  const auto code = getParam(params, "code");
  if (!code || code->empty()) {
    return Result<Pasted, std::string>::err("The URL does not contain an authorization code");
  }
  return Result<Pasted, std::string>::ok(Pasted{.url = url, .params = params, .code = code});
}

Result<void, std::string> submit(const Submission &input, std::string_view text) {
  if (!input.received || !input.failed) {
    return Result<void, std::string>::err("submission callbacks are required");
  }
  auto result = pasted(text, input.state);
  if (!result) return Result<void, std::string>::err(result.error());
  if (result.value().error) {
    input.failed(*result.value().error);
    return Result<void, std::string>::ok();
  }
  input.received(*result.value().code, result.value().params, *result.value().url);
  return Result<void, std::string>::ok();
}

}  // namespace lazycode::ai::oauth_redirect
