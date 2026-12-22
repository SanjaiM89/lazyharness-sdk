#include "schema/identifier.hpp"

#include <chrono>
#include <mutex>
#include <random>

namespace lazycode::schema::identifier {
namespace {

constexpr size_t length = 26;
constexpr char chars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";

struct State {
  std::mutex mutex;
  int64_t lastTimestamp = 0;
  // The millisecond encoded in the ID. It runs ahead of lastTimestamp when one
  // millisecond mints more IDs than the 12-bit counter holds, so the counter
  // never spills into the timestamp bits of an ID from a later millisecond.
  int64_t lastTime = 0;
  int counter = 0;
};

State &state() {
  static State value;
  return value;
}

int64_t nowMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

}  // namespace

std::string create(bool descending, int64_t timestamp) {
  State &shared = state();
  std::lock_guard lock(shared.mutex);
  const int64_t time = timestamp < 0 ? nowMillis() : timestamp;
  if (time < shared.lastTimestamp || time > shared.lastTime) {
    shared.lastTime = time;
    shared.counter = 0;
  }
  shared.lastTimestamp = time;
  if (shared.counter == 0xfff) {
    shared.lastTime++;
    shared.counter = 0;
  }
  shared.counter++;

  const uint64_t current =
      static_cast<uint64_t>(shared.lastTime) * 0x1000ull + static_cast<uint64_t>(shared.counter);
  const uint64_t value = descending ? ~current : current;
  std::string out;
  constexpr char hex[] = "0123456789abcdef";
  for (int index = 0; index < 6; index++) {
    const uint64_t byte = (value >> (40 - 8 * index)) & 0xffull;
    out.push_back(hex[byte >> 4]);
    out.push_back(hex[byte & 0xf]);
  }

  static std::mutex randomMutex;
  static std::mt19937 engine(std::random_device{}());
  std::uniform_int_distribution<int> byte(0, 255);
  for (size_t index = 0; index < length - 12; index++) {
    int value255 = 0;
    {
      std::lock_guard randomLock(randomMutex);
      value255 = byte(engine);
    }
    out.push_back(chars[value255 % 62]);
  }
  return out;
}

std::string ascending() { return create(false); }

std::string descending() { return create(true); }

}  // namespace lazycode::schema::identifier
