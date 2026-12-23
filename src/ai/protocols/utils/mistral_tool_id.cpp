#include "ai/protocols/utils/mistral_tool_id.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <map>
#include <set>
#include <string>

#include "util/js_text.hpp"

namespace lazycode::ai::protocols::utils::mistral_tool_id {

namespace {

constexpr uint32_t IMUL_MASK = 16777619u;

std::string base36(uint32_t value) {
  static constexpr char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
  std::string out;
  do {
    out.push_back(digits[value % 36]);
    value /= 36;
  } while (value != 0);
  std::reverse(out.begin(), out.end());
  while (out.size() < 7) out.insert(out.begin(), '0');
  return out;
}

std::string hashWithSeed(const std::string &value, uint32_t seed) {
  uint32_t result = seed;
  for (const char16_t unit : lazycode::util::utf8ToUtf16(value)) {
    result = (result ^ static_cast<uint32_t>(unit)) * IMUL_MASK;
  }
  return base36(result);
}

}  // namespace

bool valid(const std::string &id) {
  if (id.size() != 9) return false;
  for (const char c : id) {
    const bool alphanumeric = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    if (!alphanumeric) return false;
  }
  return true;
}

std::string hash(const std::string &value) {
  const std::string joined = hashWithSeed(value, 2166136261u) + hashWithSeed(value, 2246822519u);
  return joined.size() > 9 ? joined.substr(joined.size() - 9) : joined;
}

std::function<std::string(const std::string &)> idNormalizer(const std::vector<std::string> &ids) {
  std::set<std::string> used;
  for (const std::string &id : ids) {
    if (valid(id)) used.insert(id);
  }
  auto normalized = std::make_shared<std::map<std::string, std::string>>();
  return [used, normalized](const std::string &id) mutable -> std::string {
    if (valid(id)) return id;
    const auto previous = normalized->find(id);
    if (previous != normalized->end()) return previous->second;
    int attempt = 0;
    std::string candidate = hash(id);
    while (used.contains(candidate)) candidate = hash(id + ":" + std::to_string(++attempt));
    used.insert(candidate);
    (*normalized)[id] = candidate;
    return candidate;
  };
}

}  // namespace lazycode::ai::protocols::utils::mistral_tool_id
