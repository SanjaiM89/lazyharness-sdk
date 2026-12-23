#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"

namespace lazycode::schema::session_event {

enum class UsageSource { title, compaction, generate };
std::string_view toString(UsageSource value);

enum class InterruptedReason { user, shutdown, superseded, inactivity };
std::string_view toString(InterruptedReason value);

// The only finish a failed step may override with.
enum class StepFailedFinish { contentFilter };
std::string_view toString(StepFailedFinish value);

const event::Definition &Created();
const event::Definition &AgentSelected();
const event::Definition &ModelSelected();
const event::Definition &Moved();
const event::Definition &Renamed();
const event::Definition &MetadataUpdated();
const event::Definition &Permissions();
const event::Definition &Viewed();
const event::Definition &Archived();
const event::Definition &Unarchived();
const event::Definition &MessageContentUpdated();
const event::Definition &UsageRecorded();
const event::Definition &UsageUpdated();
const event::Definition &Deleted();
const event::Definition &Forked();
const event::Definition &InboxDelivered();
const event::Definition &InboxEnqueued();
const event::Definition &InboxCancelled();
const event::Definition &InboxDeliveryChanged();
const event::Definition &InstructionsUpdated();
const event::Definition &Synthetic();
const event::Definition &RetryScheduled();

namespace execution {
const event::Definition &Started();
const event::Definition &Succeeded();
const event::Definition &Failed();
const event::Definition &Interrupted();
}  // namespace execution

namespace skill {
const event::Definition &Activated();
}  // namespace skill

namespace shell {
const event::Definition &Started();
const event::Definition &Ended();
}  // namespace shell

namespace step {
const event::Definition &Started();
const event::Definition &FirstToken();
const event::Definition &Streamed();
const event::Definition &Ended();
const event::Definition &Failed();
}  // namespace step

namespace text {
const event::Definition &Started();
const event::Definition &Delta();
const event::Definition &Ended();
}  // namespace text

namespace reasoning {
const event::Definition &Started();
const event::Definition &Delta();
const event::Definition &Ended();
}  // namespace reasoning

namespace tool {
namespace input {
const event::Definition &Started();
const event::Definition &Delta();
const event::Definition &Ended();
}  // namespace input

const event::Definition &Called();
const event::Definition &Durable();
const event::Definition &Progress();
const event::Definition &Success();
const event::Definition &Failed();
}  // namespace tool

namespace compaction {
const event::Definition &Started();
const event::Definition &Delta();
const event::Definition &Ended();
const event::Definition &Failed();
}  // namespace compaction

namespace revert_event {
const event::Definition &Staged();
const event::Definition &Cleared();
const event::Definition &Committed();
}  // namespace revert_event

const std::vector<event::Definition> &Definitions();
const std::vector<event::Definition> &DurableDefinitions();
const std::vector<event::Definition> &EphemeralDefinitions();

}  // namespace lazycode::schema::session_event

namespace lazycode::schema {

template <>
struct Codec<session_event::UsageSource> {
  static session_event::UsageSource decode(const Json &value);
  static Json encode(session_event::UsageSource value);
};

template <>
struct Codec<session_event::InterruptedReason> {
  static session_event::InterruptedReason decode(const Json &value);
  static Json encode(session_event::InterruptedReason value);
};

template <>
struct Codec<session_event::StepFailedFinish> {
  static session_event::StepFailedFinish decode(const Json &value);
  static Json encode(session_event::StepFailedFinish value);
};

}  // namespace lazycode::schema
