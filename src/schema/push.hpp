#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"

namespace lazycode::schema::push {

// A lowercase canonical UUID chosen by the phone.
using DeviceID = std::string;
bool isValidDeviceID(std::string_view value);

// Milliseconds since the Unix epoch.
using Time = int64_t;

enum class Level { all, attention, none };
std::string_view toString(Level value);
std::optional<Level> levelFromString(std::string_view value);

struct Bell {
  Level level = Level::all;
  std::optional<Time> until;

  bool operator==(const Bell &) const = default;
};

struct Settings {
  bool paused = false;
  std::optional<Time> until;

  bool operator==(const Settings &) const = default;
};

struct DeviceSettings {
  Level default_ = Level::all;

  bool operator==(const DeviceSettings &) const = default;
};

enum class Platform { android, ios };
std::string_view toString(Platform value);

struct Register {
  std::string callbackURL;
  Time expiresAt = 0;
  std::string publicKey;
  Platform platform = Platform::android;
  std::string name;
  std::optional<DeviceSettings> settings;

  bool operator==(const Register &) const = default;
};

struct Registered {
  std::string publicKey;

  bool operator==(const Registered &) const = default;
};

struct DevicePatch {
  std::optional<bool> paused;
  std::optional<DeviceSettings> settings;

  bool operator==(const DevicePatch &) const = default;
};

struct Device {
  DeviceID id;
  std::string name;
  Platform platform = Platform::android;
  Time expiresAt = 0;
  DeviceSettings settings;
  bool paused = false;
  std::map<std::string, Bell> sessions;
  struct Timestamps {
    push::Time created = 0;
    push::Time updated = 0;

    bool operator==(const Timestamps &) const = default;
  } time;

  bool operator==(const Device &) const = default;
};

struct Info {
  Settings settings;
  std::vector<Device> devices;
  std::map<std::string, Bell> sessions;

  bool operator==(const Info &) const = default;
};

// --- notification data ------------------------------------------------------

// A reply sends value, or label when there is no value.
struct Choice {
  std::string label;
  std::optional<std::string> value;
  std::optional<std::string> description;
};

// One field of a form, under the form's own key names.
struct Field {
  std::string key;
  std::string type;
  std::optional<std::string> title;
  std::optional<std::string> description;
  // True when a typed answer is accepted.
  bool custom = false;
  std::optional<std::vector<Choice>> options;
};

struct Data {
  std::optional<std::string> requestID;
  std::optional<std::string> formID;
  // The session that asked, which replies name.
  std::optional<std::string> replySessionID;
  std::optional<std::string> action;
  std::optional<std::vector<std::string>> resources;
  std::optional<double> resourceCount;
  std::optional<std::vector<std::string>> save;
  std::optional<std::vector<std::string>> decisions;
  std::optional<std::string> message;
  struct Source {
    std::string messageID;
    std::string id;
  };
  std::optional<Source> source;
  std::optional<std::string> kind;
  std::optional<double> fieldCount;
  bool inlineReply = false;
  std::optional<std::vector<Field>> fields;
  std::optional<std::string> outcome;
  std::optional<std::string> messageID;
  std::optional<std::string> idleMessageID;
  std::optional<std::string> text;
  struct Error {
    std::string type;
    std::optional<std::string> message;
    std::optional<double> status;
    std::optional<double> retryAfterMs;
  };
  std::optional<Error> error;
  // How many background jobs are still running under the session, by kind.
  std::optional<std::map<std::string, double>> background;
  bool truncated = false;
};

namespace events {

const event::Definition &Updated();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::push

namespace lazycode::schema {

template <>
struct Codec<push::Level> {
  static push::Level decode(const Json &value);
  static Json encode(push::Level value);
};

template <>
struct Codec<push::Bell> {
  static push::Bell decode(const Json &value);
  static Json encode(const push::Bell &value);
};

template <>
struct Codec<push::Settings> {
  static push::Settings decode(const Json &value);
  static Json encode(const push::Settings &value);
};

template <>
struct Codec<push::DeviceSettings> {
  static push::DeviceSettings decode(const Json &value);
  static Json encode(const push::DeviceSettings &value);
};

template <>
struct Codec<push::Platform> {
  static push::Platform decode(const Json &value);
  static Json encode(push::Platform value);
};

template <>
struct Codec<push::Register> {
  static push::Register decode(const Json &value);
  static Json encode(const push::Register &value);
};

template <>
struct Codec<push::Registered> {
  static push::Registered decode(const Json &value);
  static Json encode(const push::Registered &value);
};

template <>
struct Codec<push::DevicePatch> {
  static push::DevicePatch decode(const Json &value);
  static Json encode(const push::DevicePatch &value);
};

template <>
struct Codec<push::Device> {
  static push::Device decode(const Json &value);
  static Json encode(const push::Device &value);
};

template <>
struct Codec<push::Info> {
  static push::Info decode(const Json &value);
  static Json encode(const push::Info &value);
};

}  // namespace lazycode::schema
