#pragma once

#include <string>
#include <utility>

#include "util/result.hpp"

namespace lazycode::util::runtime_import {

// A loaded shared object. Exports are looked up by symbol name; the object is
// unloaded when the last owner is destroyed.
class Module {
 public:
  Module() = default;
  Module(Module &&other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}
  Module &operator=(Module &&other) noexcept {
    std::swap(handle_, other.handle_);
    return *this;
  }
  Module(const Module &) = delete;
  Module &operator=(const Module &) = delete;
  ~Module();

  void *symbol(const std::string &name) const;
  explicit operator bool() const { return handle_ != nullptr; }

 private:
  friend Result<Module, std::string> importModule(const std::string &specifier);
  explicit Module(void *handle) : handle_(handle) {}
  void *handle_ = nullptr;
};

// Loads a shared object (dlopen). Fails with the loader's error text.
Result<Module, std::string> importModule(const std::string &specifier);

// Resolves a module specifier to an absolute path, inferring the shared
// object extension. Relative specifiers resolve against `directory`; bare
// names are searched in `directory` and its parents, trying both `name` and
// `libname`.
Result<std::string, std::string> resolveModule(const std::string &specifier, const std::string &directory);

}  // namespace lazycode::util::runtime_import
