#pragma once

#include <asio.hpp>

#include <utility>

namespace {

// Drives an awaitable to completion on a private event loop. The awaitables
// under test do no I/O, so the loop drains as soon as they finish.
template <class T>
T runAwaitable(asio::awaitable<T> work) {
  asio::io_context context;
  auto future = asio::co_spawn(context, std::move(work), asio::use_future);
  context.run();
  return future.get();
}

}  // namespace
