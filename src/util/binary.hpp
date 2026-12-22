#pragma once

#include <cstddef>
#include <functional>
#include <utility>
#include <vector>

namespace lazycode::util::binary {

struct SearchResult {
  bool found;
  size_t index;
};

// Finds a value in a sorted array, or the index where it would be inserted.
template <class T, class Compare>
SearchResult search(const std::vector<T> &array, const std::string &id, Compare compare) {
  size_t left = 0;
  size_t right = array.size();
  while (left < right) {
    const size_t middle = left + (right - left) / 2;
    const std::string value = compare(array[middle]);
    if (value == id) return {true, middle};
    if (value < id) {
      left = middle + 1;
    } else {
      right = middle;
    }
  }
  return {false, left};
}

// Inserts before the first matching sorted value.
template <class T, class Compare>
std::vector<T> &insert(std::vector<T> &array, T item, Compare compare) {
  const std::string id = compare(item);
  size_t left = 0;
  size_t right = array.size();
  while (left < right) {
    const size_t middle = left + (right - left) / 2;
    if (compare(array[middle]) < id) {
      left = middle + 1;
    } else {
      right = middle;
    }
  }
  array.insert(array.begin() + static_cast<std::ptrdiff_t>(left), std::move(item));
  return array;
}

}  // namespace lazycode::util::binary
