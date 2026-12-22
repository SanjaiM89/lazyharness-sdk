#include "schema/form.hpp"

#include <algorithm>

#include "schema/identifier.hpp"

namespace lazycode::schema::form {


void decodeFieldBase(ObjectDecoder &fields, FieldBase &base) {
  base.key = fields.required<std::string>("key");
  base.title = fields.optional<std::string>("title");
  base.description = fields.optional<std::string>("description");
  base.required = fields.optional<bool>("required");
  base.hidden = fields.optional<bool>("hidden");
  base.when = fields.optional<std::vector<When>>("when");
}

void encodeFieldBase(Json &out, const FieldBase &base) {
  put(out, "key", base.key);
  put(out, "title", base.title);
  put(out, "description", base.description);
  put(out, "required", base.required);
  put(out, "hidden", base.hidden);
  put(out, "when", base.when);
}

std::optional<int64_t> nonNegative(ObjectDecoder &fields, const char *key) {
  auto value = fields.optional<int64_t>(key);
  if (value && *value < 0) fields.fail(key, "expected a non-negative integer");
  return value;
}

ID createID(std::optional<std::string> id) {
  if (id && !id->empty()) return *id;
  return "frm_" + identifier::ascending();
}

namespace events {

using event::field;

const event::Definition &Created() {
  static const event::Definition definition =
      event::ephemeral(event::Input{.type = "form.created", .schema = {field<Info>("form")}});
  return definition;
}

const event::Definition &Replied() {
  static const event::Definition definition = event::ephemeral(
      event::Input{.type = "form.replied",
                   .schema = {field<std::string>("id"), field<std::string>("sessionID"), field<Answer>("answer")}});
  return definition;
}

const event::Definition &Cancelled() {
  static const event::Definition definition = event::ephemeral(
      event::Input{.type = "form.cancelled",
                   .schema = {field<std::string>("id"), field<std::string>("sessionID")}});
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Created(), Replied(), Cancelled()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::form

namespace lazycode::schema {
namespace form_ns = form;

form_ns::Option Codec<form_ns::Option>::decode(const Json &value) {
  ObjectDecoder fields(value);
  form_ns::Option out;
  out.value = fields.required<std::string>("value");
  out.label = fields.required<std::string>("label");
  out.description = fields.optional<std::string>("description");
  return out;
}

Json Codec<form_ns::Option>::encode(const form_ns::Option &value) {
  Json out = Json::object();
  put(out, "value", value.value);
  put(out, "label", value.label);
  put(out, "description", value.description);
  return out;
}

form_ns::When Codec<form_ns::When>::decode(const Json &value) {
  ObjectDecoder fields(value);
  form_ns::When out;
  out.key = fields.required<std::string>("key");
  const std::string op = fields.required<std::string>("op");
  if (op == "eq") out.op = form_ns::When::Op::eq;
  else if (op == "neq") out.op = form_ns::When::Op::neq;
  else fields.fail("op", "expected eq or neq");
  out.value = fields.required<std::variant<std::string, double, bool>>("value");
  return out;
}

Json Codec<form_ns::When>::encode(const form_ns::When &value) {
  Json out = Json::object();
  put(out, "key", value.key);
  put(out, "op", std::string(value.op == form_ns::When::Op::eq ? "eq" : "neq"));
  out["value"] = std::visit([](const auto &item) { return encodeValue(item); }, value.value);
  return out;
}

namespace form {

form::StringField decodeStringField(ObjectDecoder &fields) {
  form::StringField out;
  form::decodeFieldBase(fields, out);
  if (fields.required<std::string>("type") != "string") fields.fail("type", "expected string");
  out.format = fields.optional<std::string>("format");
  if (out.format && *out.format != "email" && *out.format != "uri" && *out.format != "date" &&
      *out.format != "date-time")
    fields.fail("format", "unknown format");
  out.minLength = form::nonNegative(fields, "minLength");
  out.maxLength = form::nonNegative(fields, "maxLength");
  out.pattern = fields.optional<std::string>("pattern");
  out.placeholder = fields.optional<std::string>("placeholder");
  out.defaultValue = fields.optional<std::string>("default");
  out.options = fields.optional<std::vector<form::Option>>("options");
  out.custom = fields.optional<bool>("custom");
  return out;
}

Json encodeStringField(const form::StringField &value) {
  Json out = Json::object();
  form::encodeFieldBase(out, value);
  out["type"] = "string";
  put(out, "format", value.format);
  put(out, "minLength", value.minLength);
  put(out, "maxLength", value.maxLength);
  put(out, "pattern", value.pattern);
  put(out, "placeholder", value.placeholder);
  put(out, "default", value.defaultValue);
  put(out, "options", value.options);
  put(out, "custom", value.custom);
  return out;
}

template <class T>
T decodeNumberLike(ObjectDecoder &fields, const char *typeName) {
  T out;
  form::decodeFieldBase(fields, out);
  if (fields.required<std::string>("type") != typeName) fields.fail("type", std::string("expected ") + typeName);
  out.minimum = fields.optional<double>("minimum");
  out.maximum = fields.optional<double>("maximum");
  out.defaultValue = fields.optional<double>("default");
  return out;
}

template <class T>
Json encodeNumberLike(const T &value, const char *typeName) {
  Json out = Json::object();
  form::encodeFieldBase(out, value);
  out["type"] = typeName;
  put(out, "minimum", value.minimum);
  put(out, "maximum", value.maximum);
  put(out, "default", value.defaultValue);
  return out;
}

}  // namespace form

form_ns::Field Codec<form_ns::Field>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "string") return form_ns::decodeStringField(fields);
  if (type == "number") return form_ns::decodeNumberLike<form_ns::NumberField>(fields, "number");
  if (type == "integer") return form_ns::decodeNumberLike<form_ns::IntegerField>(fields, "integer");
  if (type == "boolean") {
    form_ns::BooleanField out;
    form_ns::decodeFieldBase(fields, out);
    if (fields.required<std::string>("type") != "boolean") fields.fail("type", "expected boolean");
    out.defaultValue = fields.optional<bool>("default");
    return out;
  }
  if (type == "multiselect") {
    form_ns::MultiselectField out;
    form_ns::decodeFieldBase(fields, out);
    if (fields.required<std::string>("type") != "multiselect") fields.fail("type", "expected multiselect");
    out.options = fields.required<std::vector<form_ns::Option>>("options");
    out.minItems = form_ns::nonNegative(fields, "minItems");
    out.maxItems = form_ns::nonNegative(fields, "maxItems");
    out.custom = fields.optional<bool>("custom");
    out.defaultValue = fields.optional<std::vector<std::string>>("default");
    return out;
  }
  if (type == "external") {
    form_ns::ExternalField out;
    out.key = fields.required<std::string>("key");
    out.url = fields.required<std::string>("url");
    out.title = fields.optional<std::string>("title");
    out.description = fields.optional<std::string>("description");
    return out;
  }
  fields.fail("type", "unknown field type");
}

Json Codec<form_ns::Field>::encode(const form_ns::Field &value) {
  return std::visit(
      [](const auto &item) -> Json {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, form_ns::StringField>) {
          return form_ns::encodeStringField(item);
        } else if constexpr (std::is_same_v<T, form_ns::NumberField>) {
          return form_ns::encodeNumberLike(item, "number");
        } else if constexpr (std::is_same_v<T, form_ns::IntegerField>) {
          return form_ns::encodeNumberLike(item, "integer");
        } else if constexpr (std::is_same_v<T, form_ns::BooleanField>) {
          Json out = Json::object();
          form_ns::encodeFieldBase(out, item);
          out["type"] = "boolean";
          put(out, "default", item.defaultValue);
          return out;
        } else if constexpr (std::is_same_v<T, form_ns::MultiselectField>) {
          Json out = Json::object();
          form_ns::encodeFieldBase(out, item);
          out["type"] = "multiselect";
          put(out, "options", item.options);
          put(out, "minItems", item.minItems);
          put(out, "maxItems", item.maxItems);
          put(out, "custom", item.custom);
          put(out, "default", item.defaultValue);
          return out;
        } else {
          Json out = Json::object();
          put(out, "key", item.key);
          out["type"] = "external";
          put(out, "url", item.url);
          put(out, "title", item.title);
          put(out, "description", item.description);
          return out;
        }
      },
      value);
}

form_ns::Fields Codec<form_ns::Fields>::decode(const Json &value) {
  if (!value.is_array() || value.empty()) detail::mismatch("non-empty array", value);
  form_ns::Fields out;
  for (const auto &item : value) out.items.push_back(decodeValue<form_ns::Field>(item));
  return out;
}

Json Codec<form_ns::Fields>::encode(const form_ns::Fields &value) {
  Json out = Json::array();
  for (const auto &item : value.items) out.push_back(encodeValue(item));
  return out;
}

form_ns::Info Codec<form_ns::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  form_ns::Info out;
  out.id = fields.required<std::string>("id");
  out.sessionID = fields.required<std::string>("sessionID");
  out.title = fields.required<std::string>("title");
  out.metadata = fields.optional<form_ns::Metadata>("metadata");
  out.fields = fields.required<form_ns::Fields>("fields");
  return out;
}

Json Codec<form_ns::Info>::encode(const form_ns::Info &value) {
  Json out = Json::object();
  put(out, "id", value.id);
  put(out, "sessionID", value.sessionID);
  put(out, "title", value.title);
  put(out, "metadata", value.metadata);
  put(out, "fields", value.fields);
  return out;
}

form_ns::Value Codec<form_ns::Value>::decode(const Json &value) {
  if (value.is_string()) return value.get<std::string>();
  if (value.is_number()) return value.get<double>();
  if (value.is_boolean()) return value.get<bool>();
  if (value.is_array()) return decodeValue<std::vector<std::string>>(value);
  detail::mismatch("string, number, boolean or array of strings", value);
}

Json Codec<form_ns::Value>::encode(const form_ns::Value &value) {
  return std::visit([](const auto &item) { return encodeValue(item); }, value);
}

form_ns::State Codec<form_ns::State>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string status = fields.required<std::string>("status");
  if (status == "pending") return form_ns::Pending{};
  if (status == "answered") return form_ns::Answered{fields.required<form_ns::Answer>("answer")};
  if (status == "cancelled") return form_ns::Cancelled{fields.optional<std::string>("message")};
  fields.fail("status", "unknown form state");
}

Json Codec<form_ns::State>::encode(const form_ns::State &value) {
  Json out = Json::object();
  std::visit(
      [&out](const auto &item) {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, form_ns::Pending>) {
          out["status"] = "pending";
        } else if constexpr (std::is_same_v<T, form_ns::Answered>) {
          out["status"] = "answered";
          put(out, "answer", item.answer);
        } else {
          out["status"] = "cancelled";
          put(out, "message", item.message);
        }
      },
      value);
  return out;
}

form_ns::Detail Codec<form_ns::Detail>::decode(const Json &value) {
  ObjectDecoder fields(value);
  form_ns::Detail out;
  out.info = decodeValue<form_ns::Info>(value);
  out.state = fields.required<form_ns::State>("state");
  return out;
}

Json Codec<form_ns::Detail>::encode(const form_ns::Detail &value) {
  Json out = encodeValue(value.info);
  put(out, "state", value.state);
  return out;
}

form_ns::Reply Codec<form_ns::Reply>::decode(const Json &value) {
  ObjectDecoder fields(value);
  return form_ns::Reply{fields.required<form_ns::Answer>("answer")};
}

Json Codec<form_ns::Reply>::encode(const form_ns::Reply &value) {
  Json out = Json::object();
  put(out, "answer", value.answer);
  return out;
}

}  // namespace lazycode::schema
