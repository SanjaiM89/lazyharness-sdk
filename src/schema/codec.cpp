#include "schema/codec.hpp"

namespace lazycode::schema {

std::string DecodeError::message() const {
  std::string out;
  for (const auto &issue : issues) {
    if (!out.empty()) out += "; ";
    out += issue.path.empty() ? issue.message : issue.path + ": " + issue.message;
  }
  return out.empty() ? "decode failed" : out;
}

DecodeFailure::DecodeFailure(DecodeError error) : error(std::move(error)), rendered_(this->error.message()) {}

const char *DecodeFailure::what() const noexcept { return rendered_.c_str(); }

ObjectDecoder::ObjectDecoder(const Json &value, std::string path) : value_(value), path_(std::move(path)) {
  if (!value_.is_object()) detail::mismatch("object", value_);
}

const Json *ObjectDecoder::find(std::string_view key) const {
  if (!value_.is_object()) return nullptr;
  const auto found = value_.find(std::string(key));
  if (found == value_.end()) return nullptr;
  return &*found;
}

DecodeError ObjectDecoder::prefixed(const DecodeError &error, std::string_view key) const {
  DecodeError result = error;
  for (auto &issue : result.issues) {
    issue.path = path_.empty() ? std::string(key) + (issue.path.empty() ? "" : "." + issue.path)
                               : path_ + "." + std::string(key) + (issue.path.empty() ? "" : "." + issue.path);
  }
  return result;
}

void ObjectDecoder::fail(std::string_view key, std::string message) const {
  const std::string path = path_.empty() ? std::string(key) : path_ + "." + std::string(key);
  throw DecodeFailure{DecodeError{{Issue{path, std::move(message)}}}};
}

void ObjectDecoder::failHere(std::string message) const {
  throw DecodeFailure{DecodeError{{Issue{path_, std::move(message)}}}};
}

void putJson(Json &out, const char *key, const Json &value) { out[key] = value; }

}  // namespace lazycode::schema
