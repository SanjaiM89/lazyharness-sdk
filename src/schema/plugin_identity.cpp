#include "schema/plugin_identity.hpp"

namespace lazycode::schema::plugin_identity {

std::string identity(const Model &model) {
  return "# Your Model\n- Name: " + model.name + "\n- Provider ID: " + model.ref.providerID +
         "\n- Model ID: " + model.ref.id;
}

}  // namespace lazycode::schema::plugin_identity
