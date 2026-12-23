#pragma once

#include <vector>

namespace lazycode::ai::protocols::utils::speaker_turns {

// Split an ordered token list into runs of consecutive tokens with the same
// speaker.
template <class Item, class Speaker>
std::vector<std::vector<Item>> group(const std::vector<Item> &items, Speaker speaker) {
  std::vector<std::vector<Item>> turns;
  for (const Item &item : items) {
    if (turns.empty() || speaker(turns.back().front()) != speaker(item)) {
      turns.push_back({item});
    } else {
      turns.back().push_back(item);
    }
  }
  return turns;
}

}  // namespace lazycode::ai::protocols::utils::speaker_turns
