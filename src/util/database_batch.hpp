#pragma once

#include <cstddef>
#include <vector>

namespace lazycode::util::database_batch {

// Durable Object SQLite rejects statements binding more than 100 parameters.
inline constexpr std::size_t MaxBoundParameters = 100;

// Splits items into batches whose statement binds at most MaxBoundParameters:
// perItem parameters per item plus fixed for the rest of the statement.
template <class T>
std::vector<std::vector<T>> batches(const std::vector<T> &items, std::size_t perItem, std::size_t fixed = 0) {
  if (items.empty()) return {};
  if (perItem == 0) return {};
  const std::size_t available = MaxBoundParameters > fixed ? MaxBoundParameters - fixed : 0;
  const std::size_t size = available / perItem > 0 ? available / perItem : 1;
  std::vector<std::vector<T>> result;
  for (std::size_t start = 0; start < items.size(); start += size) {
    const std::size_t end = std::min(start + size, items.size());
    result.emplace_back(items.begin() + static_cast<std::ptrdiff_t>(start),
                        items.begin() + static_cast<std::ptrdiff_t>(end));
  }
  return result;
}

// Multi-row insert batching: one parameter per column of each row. The
// upstream drizzle table metadata is replaced by an explicit column count.
template <class T>
std::vector<std::vector<T>> insertBatches(const std::vector<T> &rows, std::size_t columns, std::size_t fixed = 0) {
  return batches(rows, columns, fixed);
}

}  // namespace lazycode::util::database_batch
