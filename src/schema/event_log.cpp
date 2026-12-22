#include "schema/event_log.hpp"

namespace lazycode::schema {

event_log::Synced Codec<event_log::Synced>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type != "log.synced") fields.fail("type", "expected log.synced");
  event_log::Synced synced;
  synced.aggregateID = fields.required<std::string>("aggregateID");
  if (fields.has("seq")) {
    const int64_t seq = fields.required<int64_t>("seq");
    if (seq < 0) fields.fail("seq", "expected a non-negative integer");
    synced.seq = seq;
  }
  return synced;
}

Json Codec<event_log::Synced>::encode(const event_log::Synced &value) {
  Json out = Json::object();
  out["type"] = "log.synced";
  out["aggregateID"] = value.aggregateID;
  put(out, "seq", value.seq);
  return out;
}

}  // namespace lazycode::schema
