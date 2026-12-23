#include "schema/event.hpp"

#include <atomic>
#include <stdexcept>

#include "schema/identifier.hpp"
#include "schema/location.hpp"

namespace lazycode::schema::event {
namespace {

std::atomic<uint64_t> nextIdentity{1};

}  // namespace

struct Definition::State {
  std::string type;
  std::string identifier;
  Durability durability = Durability::ephemeral;
  std::optional<DurableInfo> durable;
  std::vector<Field> schema;
  uint64_t identity = 0;

  Result<Json, DecodeError> decodeFields(const Json &value) const {
    if (!value.is_object()) {
      return Result<Json, DecodeError>::err(DecodeError{{Issue{"", "expected object"}}});
    }
    Json out = Json::object();
    for (const auto &field : schema) {
      const auto found = value.find(field.name);
      if (found == value.end()) {
        if (field.optional) continue;
        if (field.decodingDefault) {
          out[field.name] = *field.decodingDefault;
          continue;
        }
        return Result<Json, DecodeError>::err(
            DecodeError{{Issue{field.name, "missing required property"}}});
      }
      auto decoded = field.decode(*found);
      if (!decoded) {
        for (auto &issue : decoded.error().issues) {
          if (!issue.path.empty()) issue.path = field.name + "." + issue.path;
          else issue.path = field.name;
        }
        return Result<Json, DecodeError>::err(decoded.error());
      }
      out[field.name] = std::move(decoded).value();
    }
    return Result<Json, DecodeError>::ok(std::move(out));
  }

  Json encodeFields(const Json &value) const {
    Json out = Json::object();
    for (const auto &field : schema) {
      const auto found = value.find(field.name);
      if (found == value.end()) {
        if (field.optional) continue;
        throw DecodeFailure{DecodeError{{Issue{field.name, "missing required property"}}}};
      }
      out[field.name] = field.encode(*found);
    }
    return out;
  }
};

const std::string &Definition::type() const {
  static const std::string empty;
  return state_ ? state_->type : empty;
}

const std::string &Definition::identifier() const {
  static const std::string empty;
  return state_ ? state_->identifier : empty;
}

Durability Definition::durability() const { return state_ ? state_->durability : Durability::ephemeral; }

const std::optional<DurableInfo> &Definition::durable() const {
  static const std::optional<DurableInfo> empty;
  return state_ ? state_->durable : empty;
}

Result<Json, DecodeError> Definition::decodeData(const Json &value) const {
  if (!state_) return Result<Json, DecodeError>::err(DecodeError{{Issue{"", "empty definition"}}});
  return state_->decodeFields(value);
}

Json Definition::encodeData(const Json &value) const {
  if (!state_) throw DecodeFailure{DecodeError{{Issue{"", "empty definition"}}}};
  return state_->encodeFields(value);
}

Result<Json, DecodeError> Definition::decodePayload(const Json &value) const {
  ObjectDecoder fields(value);
  try {
    Json out = Json::object();
    out["id"] = encodeValue(fields.required<std::string>("id"));
    if (!out["id"].get<std::string>().starts_with("evt_")) fields.fail("id", "expected an event ID");
    out["created"] = encodeValue(fields.required<double>("created"));
    if (fields.has("metadata")) {
      const Json &metadata = fields.value()["metadata"];
      if (!metadata.is_object()) fields.fail("metadata", "expected object");
      out["metadata"] = metadata;
    }
    const std::string type = fields.required<std::string>("type");
    if (type != state_->type) fields.fail("type", "expected " + state_->type);
    out["type"] = type;
    if (state_->durable) {
      if (!fields.has("durable")) fields.fail("durable", "missing required property");
      ObjectDecoder durableFields(fields.value()["durable"], "durable");
      Json durableOut = Json::object();
      durableOut["aggregateID"] = encodeValue(durableFields.required<std::string>("aggregateID"));
      const int64_t seq = durableFields.required<int64_t>("seq");
      if (seq < 0) durableFields.fail("seq", "expected a non-negative integer");
      durableOut["seq"] = seq;
      const int64_t version = durableFields.required<int64_t>("version");
      if (version != state_->durable->version) durableFields.fail("version", "unexpected durable version");
      durableOut["version"] = version;
      out["durable"] = std::move(durableOut);
    }
    if (fields.has("location")) out["location"] = encodeValue(fields.required<location::Ref>("location"));
    if (!fields.has("data")) fields.fail("data", "missing required property");
    auto data = decodeData(fields.value()["data"]);
    if (!data) return Result<Json, DecodeError>::err(data.error());
    out["data"] = std::move(data).value();
    return Result<Json, DecodeError>::ok(std::move(out));
  } catch (const DecodeFailure &failure) {
    return Result<Json, DecodeError>::err(failure.error);
  }
}

Json Definition::encodePayload(const Json &value) const {
  ObjectDecoder fields(value);
  Json out = Json::object();
  out["id"] = fields.required<std::string>("id");
  out["created"] = fields.required<double>("created");
  if (value.contains("metadata")) out["metadata"] = value["metadata"];
  const std::string type = fields.required<std::string>("type");
  if (type != state_->type) fields.fail("type", "expected " + state_->type);
  out["type"] = type;
  if (state_->durable) {
    if (!value.contains("durable")) fields.fail("durable", "missing required property");
    ObjectDecoder durableFields(value["durable"], "durable");
    Json durableOut = Json::object();
    durableOut["aggregateID"] = durableFields.required<std::string>("aggregateID");
    durableOut["seq"] = durableFields.required<int64_t>("seq");
    const int64_t version = durableFields.required<int64_t>("version");
    if (version != state_->durable->version) durableFields.fail("version", "unexpected durable version");
    durableOut["version"] = version;
    out["durable"] = std::move(durableOut);
  }
  if (value.contains("location")) out["location"] = encodeValue(fields.required<location::Ref>("location"));
  out["data"] = encodeData(value.at("data"));
  return out;
}

Definition durable(Input input) {
  if (!input.durable) throw std::invalid_argument("durable event needs durable info");
  auto state = std::make_shared<Definition::State>();
  state->type = input.type;
  state->identifier = input.identifier.value_or(input.type);
  state->durability = Durability::durable;
  state->durable = input.durable;
  state->schema = std::move(input.schema);
  state->identity = nextIdentity++;
  Definition definition(std::move(state));
  definition.identity_ = definition.state_.get();
  return definition;
}

Definition ephemeral(Input input) {
  auto state = std::make_shared<Definition::State>();
  state->type = input.type;
  state->identifier = input.identifier.value_or(input.type);
  state->durability = Durability::ephemeral;
  state->schema = std::move(input.schema);
  state->identity = nextIdentity++;
  Definition definition(std::move(state));
  definition.identity_ = definition.state_.get();
  return definition;
}

std::vector<Definition> inventory(std::vector<Definition> definitions) { return definitions; }

std::map<std::string, Definition> latest(const std::vector<Definition> &definitions) {
  std::map<std::string, Definition> result;
  for (const auto &definition : definitions) {
    const auto existing = result.find(definition.type());
    if (existing == result.end()) {
      result.emplace(definition.type(), definition);
      continue;
    }
    if (definition.isDurable() && existing->second.isDurable() &&
        definition.durable()->version != existing->second.durable()->version) {
      if (definition.durable()->version > existing->second.durable()->version) existing->second = definition;
      continue;
    }
    if (definition != existing->second) {
      throw std::runtime_error("Duplicate latest event definition for " + definition.type());
    }
  }
  return result;
}

std::string versionedType(const std::string &type, int64_t version) {
  return type + "." + std::to_string(version);
}

std::map<std::string, Definition> durableMap(const std::vector<Definition> &definitions) {
  std::map<std::string, Definition> result;
  for (const auto &definition : definitions) {
    if (definition.durability() != Durability::durable) continue;
    const std::string key = versionedType(definition.type(), definition.durable()->version);
    if (result.contains(key)) throw std::runtime_error("Duplicate durable event definition for " + key);
    result.emplace(key, definition);
  }
  return result;
}

}  // namespace lazycode::schema::event
