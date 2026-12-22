#include "util/teardown.hpp"

#include <chrono>
#include <memory>

namespace lazycode::util::teardown {
namespace {

struct Entry {
  std::string label;
  int64_t since;
};

std::vector<std::shared_ptr<Entry>> &entries() {
  static std::vector<std::shared_ptr<Entry>> value;
  return value;
}

int64_t nowMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

}  // namespace

std::function<void()> track(const std::string &label) {
  auto entry = std::make_shared<Entry>(Entry{label, nowMillis()});
  entries().push_back(entry);
  return [entry]() {
    auto &list = entries();
    for (auto it = list.begin(); it != list.end(); ++it) {
      if (it->get() == entry.get()) {
        list.erase(it);
        return;
      }
    }
  };
}

std::vector<Pending> pending(int64_t now) {
  const int64_t at = now < 0 ? nowMillis() : now;
  std::vector<Pending> out;
  for (const auto &entry : entries()) out.push_back({entry->label, at - entry->since});
  return out;
}

}  // namespace lazycode::util::teardown
