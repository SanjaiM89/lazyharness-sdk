#include "schema/session_inbox.hpp"

#include <type_traits>

namespace lazycode::schema::session_inbox {

std::string_view toString(Delivery value) { return value == Delivery::steer ? "steer" : "queue"; }

}  // namespace lazycode::schema::session_inbox

namespace lazycode::schema {
namespace inbox = session_inbox;

namespace {

inbox::Enqueued decodeEnqueued(ObjectDecoder &fields) {
  inbox::Enqueued out;
  out.id = fields.required<std::string>("id");
  if (!session_message::isValidID(out.id)) fields.fail("id", "expected a msg_ message id");
  out.sessionID = fields.required<std::string>("sessionID");
  if (!session_id::isValid(out.sessionID)) fields.fail("sessionID", "expected a ses session id");
  if (!fields.has("time")) fields.fail("time", "missing required property");
  ObjectDecoder timeFields(fields.value().at("time"));
  out.time.created = timeFields.required<double>("created");
  return out;
}

Json encodeEnqueued(const inbox::Enqueued &value) {
  return Json{{"id", value.id}, {"sessionID", value.sessionID}, {"time", Json{{"created", value.time.created}}}};
}

inbox::Delivery decodeDelivery(ObjectDecoder &fields) {
  const std::string text = fields.required<std::string>("delivery");
  if (text == "steer") return inbox::Delivery::steer;
  if (text == "queue") return inbox::Delivery::queue;
  fields.fail("delivery", "unknown delivery");
}

void decodeEmptyPayload(ObjectDecoder &fields) {
  if (!fields.has("payload")) fields.fail("payload", "missing required property");
  if (!fields.value().at("payload").is_object()) fields.fail("payload", "expected object");
}

inbox::Item decodeItem(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "user") {
    inbox::ItemUser out;
    out.payload = fields.required<inbox::UserPayload>("payload");
    out.delivery = decodeDelivery(fields);
    return out;
  }
  if (type == "synthetic") {
    inbox::ItemSynthetic out;
    out.payload = fields.required<inbox::SyntheticPayload>("payload");
    out.delivery = decodeDelivery(fields);
    return out;
  }
  if (type == "compaction") {
    inbox::ItemCompaction out;
    decodeEmptyPayload(fields);
    out.delivery = decodeDelivery(fields);
    return out;
  }
  if (type == "move") {
    inbox::ItemMove out;
    out.payload = fields.required<inbox::MovePayload>("payload");
    out.delivery = decodeDelivery(fields);
    return out;
  }
  fields.fail("type", "unknown inbox item");
}

Json encodeItem(const inbox::Item &value) {
  return std::visit(
      [](const auto &item) {
        using T = std::decay_t<decltype(item)>;
        Json out = Json::object();
        if constexpr (std::is_same_v<T, inbox::ItemUser>) {
          out["type"] = "user";
          out["payload"] = encodeValue(item.payload);
        } else if constexpr (std::is_same_v<T, inbox::ItemSynthetic>) {
          out["type"] = "synthetic";
          out["payload"] = encodeValue(item.payload);
        } else if constexpr (std::is_same_v<T, inbox::ItemCompaction>) {
          out["type"] = "compaction";
          out["payload"] = Json::object();
        } else {
          out["type"] = "move";
          out["payload"] = encodeValue(item.payload);
        }
        out["delivery"] = inbox::toString(item.delivery);
        return out;
      },
      value);
}

inbox::Info decodeInfo(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "user") {
    inbox::User out;
    out.enqueued = decodeEnqueued(fields);
    out.payload = fields.required<inbox::UserPayload>("payload");
    out.delivery = decodeDelivery(fields);
    return out;
  }
  if (type == "synthetic") {
    inbox::Synthetic out;
    out.enqueued = decodeEnqueued(fields);
    out.payload = fields.required<inbox::SyntheticPayload>("payload");
    out.delivery = decodeDelivery(fields);
    return out;
  }
  if (type == "compaction") {
    inbox::Compaction out;
    out.enqueued = decodeEnqueued(fields);
    decodeEmptyPayload(fields);
    out.delivery = decodeDelivery(fields);
    return out;
  }
  if (type == "move") {
    inbox::Move out;
    out.enqueued = decodeEnqueued(fields);
    out.payload = fields.required<inbox::MovePayload>("payload");
    out.delivery = decodeDelivery(fields);
    return out;
  }
  fields.fail("type", "unknown inbox item");
}

inbox::MediaInfo decodeMediaInfo(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "user") {
    inbox::MediaUser out;
    out.enqueued = decodeEnqueued(fields);
    out.payload = fields.required<inbox::MediaUserPayload>("payload");
    out.delivery = decodeDelivery(fields);
    return out;
  }
  if (type == "synthetic") {
    inbox::Synthetic out;
    out.enqueued = decodeEnqueued(fields);
    out.payload = fields.required<inbox::SyntheticPayload>("payload");
    out.delivery = decodeDelivery(fields);
    return out;
  }
  if (type == "compaction") {
    inbox::Compaction out;
    out.enqueued = decodeEnqueued(fields);
    decodeEmptyPayload(fields);
    out.delivery = decodeDelivery(fields);
    return out;
  }
  if (type == "move") {
    inbox::Move out;
    out.enqueued = decodeEnqueued(fields);
    out.payload = fields.required<inbox::MovePayload>("payload");
    out.delivery = decodeDelivery(fields);
    return out;
  }
  fields.fail("type", "unknown inbox item");
}

template <class Message>
Json encodeInfo(const Message &value) {
  return std::visit(
      [](const auto &item) {
        using T = std::decay_t<decltype(item)>;
        Json out = encodeEnqueued(item.enqueued);
        if constexpr (std::is_same_v<T, inbox::User> || std::is_same_v<T, inbox::MediaUser>) {
          out["type"] = "user";
          out["payload"] = encodeValue(item.payload);
        } else if constexpr (std::is_same_v<T, inbox::Synthetic>) {
          out["type"] = "synthetic";
          out["payload"] = encodeValue(item.payload);
        } else if constexpr (std::is_same_v<T, inbox::Compaction>) {
          out["type"] = "compaction";
          out["payload"] = Json::object();
        } else {
          out["type"] = "move";
          out["payload"] = encodeValue(item.payload);
        }
        out["delivery"] = inbox::toString(item.delivery);
        return out;
      },
      value);
}

}  // namespace

inbox::Delivery Codec<inbox::Delivery>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "steer") return inbox::Delivery::steer;
  if (text == "queue") return inbox::Delivery::queue;
  detail::mismatch("a delivery mode", value);
}

Json Codec<inbox::Delivery>::encode(inbox::Delivery value) { return std::string(inbox::toString(value)); }

inbox::UserPayload Codec<inbox::UserPayload>::decode(const Json &value) {
  ObjectDecoder fields(value);
  inbox::UserPayload out;
  out.prompt.text = fields.required<std::string>("text");
  out.prompt.files = fields.optional<std::vector<prompt::FileAttachment>>("files");
  out.prompt.agents = fields.optional<std::vector<prompt::AgentAttachment>>("agents");
  out.prompt.skills = fields.optional<std::vector<prompt::SkillAttachment>>("skills");
  out.metadata = fields.optional<std::map<std::string, Json>>("metadata");
  return out;
}

Json Codec<inbox::UserPayload>::encode(const inbox::UserPayload &value) {
  Json out = Json::object();
  out["text"] = value.prompt.text;
  put(out, "files", value.prompt.files);
  put(out, "agents", value.prompt.agents);
  put(out, "skills", value.prompt.skills);
  put(out, "metadata", value.metadata);
  return out;
}

inbox::MediaUserPayload Codec<inbox::MediaUserPayload>::decode(const Json &value) {
  ObjectDecoder fields(value);
  inbox::MediaUserPayload out;
  out.prompt.text = fields.required<std::string>("text");
  out.files = fields.optional<std::vector<prompt::Attachment>>("files");
  out.prompt.agents = fields.optional<std::vector<prompt::AgentAttachment>>("agents");
  out.prompt.skills = fields.optional<std::vector<prompt::SkillAttachment>>("skills");
  out.metadata = fields.optional<std::map<std::string, Json>>("metadata");
  return out;
}

Json Codec<inbox::MediaUserPayload>::encode(const inbox::MediaUserPayload &value) {
  Json out = Json::object();
  out["text"] = value.prompt.text;
  put(out, "files", value.files);
  put(out, "agents", value.prompt.agents);
  put(out, "skills", value.prompt.skills);
  put(out, "metadata", value.metadata);
  return out;
}

inbox::SyntheticPayload Codec<inbox::SyntheticPayload>::decode(const Json &value) {
  ObjectDecoder fields(value);
  inbox::SyntheticPayload out;
  out.text = fields.required<std::string>("text");
  out.description = fields.optional<std::string>("description");
  out.metadata = fields.optional<std::map<std::string, Json>>("metadata");
  return out;
}

Json Codec<inbox::SyntheticPayload>::encode(const inbox::SyntheticPayload &value) {
  Json out = Json::object();
  out["text"] = value.text;
  put(out, "description", value.description);
  put(out, "metadata", value.metadata);
  return out;
}

inbox::MovePayload Codec<inbox::MovePayload>::decode(const Json &value) {
  ObjectDecoder fields(value);
  inbox::MovePayload out;
  out.location = fields.required<location::Ref>("location");
  out.projectID = fields.required<std::string>("projectID");
  out.subpath = fields.optional<std::string>("subpath");
  return out;
}

Json Codec<inbox::MovePayload>::encode(const inbox::MovePayload &value) {
  Json out = Json::object();
  out["location"] = encodeValue(value.location);
  out["projectID"] = value.projectID;
  put(out, "subpath", value.subpath);
  return out;
}

inbox::Item Codec<inbox::Item>::decode(const Json &value) { return decodeItem(value); }

Json Codec<inbox::Item>::encode(const inbox::Item &value) { return encodeItem(value); }

inbox::Info Codec<inbox::Info>::decode(const Json &value) { return decodeInfo(value); }

Json Codec<inbox::Info>::encode(const inbox::Info &value) { return encodeInfo(value); }

inbox::MediaInfo Codec<inbox::MediaInfo>::decode(const Json &value) { return decodeMediaInfo(value); }

Json Codec<inbox::MediaInfo>::encode(const inbox::MediaInfo &value) { return encodeInfo(value); }

}  // namespace lazycode::schema
