#include "schema/config/shell.hpp"

namespace lazycode::schema {
namespace cfg_shell = config::shell;

cfg_shell::Option Codec<cfg_shell::Option>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_shell::Option out;
  out.path = fields.required<std::string>("path");
  out.name = fields.required<std::string>("name");
  out.acceptable = fields.required<bool>("acceptable");
  return out;
}

Json Codec<cfg_shell::Option>::encode(const cfg_shell::Option &value) {
  return Json{{"path", value.path}, {"name", value.name}, {"acceptable", value.acceptable}};
}

}  // namespace lazycode::schema
