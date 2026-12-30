#include "schema/filesystem_fff.hpp"

#include <utility>

namespace lazycode::schema::filesystem::fff {

bool Adapter::available() const { return backend_ && backend_->isAvailable(); }

Result<std::unique_ptr<Picker>> Adapter::create(const Init &options) const {
  if (!backend_) return Result<std::unique_ptr<Picker>>::err(unavailable_);
  return backend_->create(options);
}

Adapter bind(std::shared_ptr<Backend> backend, std::string unavailable) {
  return Adapter(std::move(backend), std::move(unavailable));
}

Adapter workerd() { return bind(nullptr, "fff unavailable on workerd runtime"); }

}  // namespace lazycode::schema::filesystem::fff
