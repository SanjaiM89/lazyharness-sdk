#include "schema/rpc.hpp"

#include <stdexcept>

namespace lazycode::schema::rpc {

Definition define(Definition definition) {
  for (const auto &[name, method] : definition.methods) {
    (void)name;
    if (!method.errors) continue;
    for (const auto &[error, schema] : *method.errors) {
      (void)schema;
      if (error.starts_with("rpc."))
        throw std::invalid_argument("RPC error names starting with \"rpc.\" are reserved: " + error);
    }
  }
  return definition;
}

}  // namespace lazycode::schema::rpc
