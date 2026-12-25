#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/agent.hpp"
#include "schema/codec.hpp"
#include "schema/environment.hpp"
#include "schema/generate.hpp"
#include "schema/session_id.hpp"
#include "schema/session_message.hpp"
#include "schema/shell_persistent.hpp"
#include "schema/tool.hpp"

namespace lazycode::schema::job_recovery {

// A background job's recovery row: enough to find or attach to work when a
// process resumes.

struct Shell {
  session_id::SessionID sessionID;
  std::string shellID;
  std::string command;
  shell_persistent::Fields persistent;

  bool operator==(const Shell &) const = default;
};

struct Image {
  session_id::SessionID sessionID;
  std::string path;
  std::string model;

  bool operator==(const Image &) const = default;
};

struct Video {
  session_id::SessionID sessionID;
  std::string path;

  bool operator==(const Video &) const = default;
};

struct CodeMode {
  session_id::SessionID sessionID;
  std::string jobID;

  bool operator==(const CodeMode &) const = default;
};

struct Subagent {
  session_id::SessionID sessionID;
  session_id::SessionID childSessionID;
  std::string agent;
  std::string description;

  bool operator==(const Subagent &) const = default;
};

using OutstandingItem = std::variant<Shell, Image, Video, CodeMode, Subagent>;

struct Target {
  environment::Place base;
  std::optional<environment::Place> cwd;
  std::optional<agent::ID> agent;
  session_message::ID messageID;
  tool::CallID callID;
  std::vector<std::string> authorizedExternal;

  bool operator==(const Target &) const = default;
};

struct VideoRecovery {
  session_id::SessionID sessionID;
  std::string path;
  generate::VideoID videoID;
  std::optional<Target> target;

  bool operator==(const VideoRecovery &) const = default;
};

struct SubagentRecovery {
  session_id::SessionID childSessionID;
  std::string agent;
  std::string description;
  session_id::SessionID parentSessionID;
  std::optional<std::vector<OutstandingItem>> outstanding;
  // Report cursor: only turns after this sequence belong to a held subagent's
  // next report.
  std::optional<double> afterSeq;

  bool operator==(const SubagentRecovery &) const = default;
};

using Recovery = std::variant<CodeMode, Shell, Image, VideoRecovery, SubagentRecovery>;

}  // namespace lazycode::schema::job_recovery

namespace lazycode::schema {

template <>
struct Codec<job_recovery::Shell> {
  static job_recovery::Shell decode(const Json &value);
  static Json encode(const job_recovery::Shell &value);
};

template <>
struct Codec<job_recovery::Image> {
  static job_recovery::Image decode(const Json &value);
  static Json encode(const job_recovery::Image &value);
};

template <>
struct Codec<job_recovery::Video> {
  static job_recovery::Video decode(const Json &value);
  static Json encode(const job_recovery::Video &value);
};

template <>
struct Codec<job_recovery::CodeMode> {
  static job_recovery::CodeMode decode(const Json &value);
  static Json encode(const job_recovery::CodeMode &value);
};

template <>
struct Codec<job_recovery::Subagent> {
  static job_recovery::Subagent decode(const Json &value);
  static Json encode(const job_recovery::Subagent &value);
};

template <>
struct Codec<job_recovery::OutstandingItem> {
  static job_recovery::OutstandingItem decode(const Json &value);
  static Json encode(const job_recovery::OutstandingItem &value);
};

template <>
struct Codec<job_recovery::Target> {
  static job_recovery::Target decode(const Json &value);
  static Json encode(const job_recovery::Target &value);
};

template <>
struct Codec<job_recovery::VideoRecovery> {
  static job_recovery::VideoRecovery decode(const Json &value);
  static Json encode(const job_recovery::VideoRecovery &value);
};

template <>
struct Codec<job_recovery::SubagentRecovery> {
  static job_recovery::SubagentRecovery decode(const Json &value);
  static Json encode(const job_recovery::SubagentRecovery &value);
};

template <>
struct Codec<job_recovery::Recovery> {
  static job_recovery::Recovery decode(const Json &value);
  static Json encode(const job_recovery::Recovery &value);
};

}  // namespace lazycode::schema
