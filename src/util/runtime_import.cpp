#include "util/runtime_import.hpp"

#include <dlfcn.h>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace lazycode::util::runtime_import {
namespace {

namespace fs = std::filesystem;

std::vector<std::string> candidates(const std::string &specifier) {
  if (specifier.ends_with(".so") || specifier.find(".so.") != std::string::npos) return {specifier};
  return {specifier, specifier + ".so"};
}

std::optional<std::string> firstExisting(const fs::path &base) {
  for (const std::string &candidate : candidates(base.string())) {
    std::error_code error;
    if (!fs::is_regular_file(candidate, error)) continue;
    const fs::path canonical = fs::weakly_canonical(candidate, error);
    return (error ? fs::absolute(candidate, error) : canonical).string();
  }
  return std::nullopt;
}

}  // namespace

Module::~Module() {
  if (handle_) ::dlclose(handle_);
}

void *Module::symbol(const std::string &name) const {
  return handle_ ? ::dlsym(handle_, name.c_str()) : nullptr;
}

Result<Module, std::string> importModule(const std::string &specifier) {
  void *handle = ::dlopen(specifier.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (handle == nullptr) {
    const char *error = ::dlerror();
    return Result<Module, std::string>::err(error ? error : "failed to load module: " + specifier);
  }
  return Result<Module, std::string>::ok(Module(handle));
}

Result<std::string, std::string> resolveModule(const std::string &specifier, const std::string &directory) {
  using Resolved = Result<std::string, std::string>;
  const fs::path spec(specifier);
  std::vector<fs::path> bases;
  if (spec.is_absolute()) {
    bases.push_back(spec);
  } else if (specifier.starts_with("./") || specifier.starts_with("../")) {
    bases.push_back(fs::path(directory) / spec);
  } else {
    std::error_code error;
    fs::path current = fs::weakly_canonical(directory, error);
    if (error) current = fs::absolute(directory);
    while (true) {
      bases.push_back(current / spec);
      bases.push_back(current / ("lib" + specifier));
      if (!current.has_parent_path() || current.parent_path() == current) break;
      current = current.parent_path();
    }
  }
  for (const fs::path &base : bases) {
    if (auto found = firstExisting(base)) return Resolved::ok(*found);
  }
  return Resolved::err("cannot resolve module '" + specifier + "' from " + directory);
}

}  // namespace lazycode::util::runtime_import
