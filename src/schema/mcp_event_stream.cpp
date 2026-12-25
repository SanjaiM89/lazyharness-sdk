#include "schema/mcp_event_stream.hpp"

#include <algorithm>
#include <random>

namespace lazycode::schema::mcp_event_stream {
namespace {

double defaultRandom() {
  static thread_local std::mt19937 generator(std::random_device{}());
  static thread_local std::uniform_real_distribution<double> distribution(0.8, 1.2);
  return distribution(generator);
}

}  // namespace

int64_t reopenBaseDelayMs(uint64_t attempt) {
  constexpr int64_t base = 1000;
  constexpr int64_t cap = 30000;
  if (attempt >= 15) return cap;
  const int64_t delay = base * (int64_t{1} << attempt);
  return std::min(delay, cap);
}

Reopen::Reopen(Random random) : random_(random ? std::move(random) : Random(defaultRandom)) {}

int64_t Reopen::nextDelayMs() {
  const double factor = random_();
  const int64_t delay = static_cast<int64_t>(static_cast<double>(reopenBaseDelayMs(attempt_)) * factor);
  ++attempt_;
  return delay;
}

void Reopen::reset() { attempt_ = 0; }

}  // namespace lazycode::schema::mcp_event_stream

namespace lazycode::schema {
namespace mes = mcp_event_stream;

namespace {

void requireTag(ObjectDecoder &fields, std::string_view expected) {
  if (fields.required<std::string>("_tag") != expected) {
    fields.fail("_tag", "expected " + std::string(expected));
  }
}

}  // namespace

mes::EventStreamRejectedError Codec<mes::EventStreamRejectedError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, mes::EventStreamRejectedError::type);
  mes::EventStreamRejectedError out;
  out.server = fields.required<std::string>("server");
  out.code = fields.required<int64_t>("code");
  out.message = fields.required<std::string>("message");
  return out;
}

Json Codec<mes::EventStreamRejectedError>::encode(const mes::EventStreamRejectedError &value) {
  Json out = Json::object();
  out["_tag"] = mes::EventStreamRejectedError::type;
  out["server"] = value.server;
  out["code"] = value.code;
  out["message"] = value.message;
  return out;
}

mes::EventStreamTerminatedError Codec<mes::EventStreamTerminatedError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  requireTag(fields, mes::EventStreamTerminatedError::type);
  mes::EventStreamTerminatedError out;
  out.server = fields.required<std::string>("server");
  out.code = fields.required<int64_t>("code");
  out.message = fields.required<std::string>("message");
  if (fields.has("data")) out.data = Codec<Json>::decode(fields.value().at("data"));
  return out;
}

Json Codec<mes::EventStreamTerminatedError>::encode(const mes::EventStreamTerminatedError &value) {
  Json out = Json::object();
  out["_tag"] = mes::EventStreamTerminatedError::type;
  out["server"] = value.server;
  out["code"] = value.code;
  out["message"] = value.message;
  put(out, "data", value.data);
  return out;
}

}  // namespace lazycode::schema
