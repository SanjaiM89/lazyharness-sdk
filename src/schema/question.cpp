#include "schema/question.hpp"

namespace lazycode::schema {

question::Prompt Codec<question::Prompt>::decode(const Json &value) {
  ObjectDecoder fields(value);
  question::Prompt out;
  out.question = fields.required<std::string>("question");
  out.header = fields.required<std::string>("header");
  if (!fields.has("options")) fields.fail("options", "missing required property");
  for (const Json &item : fields.value().at("options")) {
    ObjectDecoder optionFields(item);
    question::Option option;
    option.label = optionFields.required<std::string>("label");
    option.description = optionFields.required<std::string>("description");
    out.options.push_back(std::move(option));
  }
  out.multiple = fields.optional<bool>("multiple");
  return out;
}

Json Codec<question::Prompt>::encode(const question::Prompt &value) {
  Json out = Json::object();
  out["question"] = value.question;
  out["header"] = value.header;
  Json options = Json::array();
  for (const auto &option : value.options) {
    options.push_back(Json{{"label", option.label}, {"description", option.description}});
  }
  out["options"] = std::move(options);
  put(out, "multiple", value.multiple);
  return out;
}

}  // namespace lazycode::schema
