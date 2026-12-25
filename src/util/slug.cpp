#include "util/slug.hpp"

#include <random>

namespace lazycode::util::slug {
namespace {

std::mt19937_64 &generator() {
  static thread_local std::mt19937_64 value(std::random_device{}());
  return value;
}

}  // namespace

const std::vector<std::string_view> &adjectives() {
  static const std::vector<std::string_view> value = {
      "brave",   "calm",   "clever", "cosmic", "crisp",  "curious", "eager",  "gentle", "glowing", "happy",
      "hidden",  "jolly",  "kind",   "lucky",  "mighty", "misty",   "neon",   "nimble", "playful", "proud",
      "quick",   "quiet",  "shiny",  "silent", "stellar", "sunny",  "swift",  "tidy",   "witty",
  };
  return value;
}

const std::vector<std::string_view> &nouns() {
  static const std::vector<std::string_view> value = {
      "cabin",    "cactus", "canyon", "circuit", "comet",  "eagle",  "engine", "falcon", "forest", "garden", "harbor",
      "island",   "knight", "lagoon", "meadow",  "moon",   "mountain", "nebula", "orchid", "otter", "panda",  "pixel",
      "planet",   "river",  "rocket", "sailor",  "squid",  "star",   "tiger",  "wizard", "wolf",
  };
  return value;
}

std::string create() {
  const auto &adj = adjectives();
  const auto &noun = nouns();
  std::uniform_int_distribution<size_t> pickAdj(0, adj.size() - 1);
  std::uniform_int_distribution<size_t> pickNoun(0, noun.size() - 1);
  auto &rng = generator();
  return std::string(adj[pickAdj(rng)]) + "-" + std::string(noun[pickNoun(rng)]);
}

}  // namespace lazycode::util::slug
