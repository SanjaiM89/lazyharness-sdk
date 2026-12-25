#include "schema/v1/config_permission.hpp"

namespace lazycode::schema::config_permission_v1 {

namespace {

[[noreturn]] void fail(std::string message) {
  throw DecodeFailure{DecodeError{{Issue{"", std::move(message)}}}};
}

Action decodeAction(const Json &value) {
  const std::string text = decodeValue<std::string>(value);
  const auto parsed = lazycode::schema::permission::effectFromString(text);
  if (!parsed) fail("expected ask, allow, or deny, got " + text);
  return *parsed;
}

Entries decodeActionEntries(const OrderedJson &value) {
  if (!value.is_object()) fail("expected an object");
  Entries out;
  out.reserve(value.size());
  for (const auto &[key, item] : value.items()) {
    try {
      out.emplace_back(key, decodeAction(item));
    } catch (const DecodeFailure &) {
      fail("expected an object of permission actions");
    }
  }
  return out;
}

}  // namespace

bool isActionOnlyKey(std::string_view key) {
  return key == "question" || key == "websearch" || key == "doom_loop";
}

Rule decodeRule(const OrderedJson &value) {
  if (value.is_string()) return decodeAction(value);
  if (value.is_object()) return decodeActionEntries(value);
  fail("expected a permission action or object");
}

Entries decodeEntries(const OrderedJson &value) { return decodeActionEntries(value); }

Info decode(const OrderedJson &value) {
  Info out;
  if (value.is_string()) {
    out.emplace_back("*", decodeAction(value));
    return out;
  }
  if (!value.is_object()) fail("expected a permission action or object");
  for (const auto &[key, item] : value.items()) {
    Rule rule = decodeRule(item);
    if (isActionOnlyKey(key) && !std::holds_alternative<Action>(rule)) {
      fail("expected question, websearch, and doom_loop to be ask, allow, or deny");
    }
    out.emplace_back(key, std::move(rule));
  }
  return out;
}

Info decode(const Json &value) {
  OrderedJson ordered = value;
  return decode(ordered);
}

Json encodeRule(const Rule &value) {
  return std::visit(
      [](const auto &item) -> Json {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, Action>) {
          return std::string(lazycode::schema::permission::toString(item));
        } else {
          Json out = Json::object();
          for (const auto &[key, action] : item) {
            out[key] = std::string(lazycode::schema::permission::toString(action));
          }
          return out;
        }
      },
      value);
}

OrderedJson encodeOrdered(const Info &value) {
  OrderedJson out = OrderedJson::object();
  for (const auto &[key, rule] : value) {
    if (const auto *action = std::get_if<Action>(&rule)) {
      out[key] = std::string(lazycode::schema::permission::toString(*action));
    } else {
      OrderedJson nested = OrderedJson::object();
      for (const auto &[resource, effect] : std::get<Entries>(rule)) {
        nested[resource] = std::string(lazycode::schema::permission::toString(effect));
      }
      out[key] = std::move(nested);
    }
  }
  return out;
}

Json encode(const Info &value) {
  Json out = Json::object();
  for (const auto &[key, rule] : value) out[key] = encodeRule(rule);
  return out;
}

}  // namespace lazycode::schema::config_permission_v1

namespace lazycode::schema {
namespace cpv1 = config_permission_v1;

cpv1::Entries Codec<cpv1::Entries>::decode(const Json &value) {
  cpv1::OrderedJson ordered = value;
  return cpv1::decodeEntries(ordered);
}

Json Codec<cpv1::Entries>::encode(const cpv1::Entries &value) {
  Json out = Json::object();
  for (const auto &[key, action] : value) {
    out[key] = std::string(lazycode::schema::permission::toString(action));
  }
  return out;
}

cpv1::Rule Codec<cpv1::Rule>::decode(const Json &value) {
  cpv1::OrderedJson ordered = value;
  return cpv1::decodeRule(ordered);
}

Json Codec<cpv1::Rule>::encode(const cpv1::Rule &value) { return cpv1::encodeRule(value); }

cpv1::Info Codec<cpv1::Info>::decode(const Json &value) { return cpv1::decode(value); }

Json Codec<cpv1::Info>::encode(const cpv1::Info &value) { return cpv1::encode(value); }

}  // namespace lazycode::schema
