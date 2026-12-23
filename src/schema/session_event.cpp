#include "schema/session_event.hpp"

#include <initializer_list>
#include <utility>

#include "schema/credential.hpp"
#include "schema/instruction.hpp"
#include "schema/instruction_entry.hpp"
#include "schema/llm.hpp"
#include "schema/location.hpp"
#include "schema/model.hpp"
#include "schema/money.hpp"
#include "schema/permission.hpp"
#include "schema/session_error.hpp"
#include "schema/session_fork.hpp"
#include "schema/session_inbox.hpp"
#include "schema/session_message.hpp"
#include "schema/session_metadata.hpp"
#include "schema/session_revert.hpp"
#include "schema/shell.hpp"
#include "schema/skill.hpp"
#include "schema/snapshot.hpp"
#include "schema/token_usage.hpp"
#include "schema/tool.hpp"

namespace lazycode::schema::session_event {
namespace {

using event::field;
using event::optionalField;

event::Definition durableEvent(std::string type, std::vector<event::Field> schema, int64_t version = 1) {
  return event::durable(event::Input{
      .type = std::move(type),
      .durable = event::DurableInfo{.version = version, .aggregate = "sessionID"},
      .schema = std::move(schema),
  });
}

event::Definition ephemeralEvent(std::string type, std::vector<event::Field> schema) {
  return event::ephemeral(event::Input{.type = std::move(type), .schema = std::move(schema)});
}

std::vector<event::Field> withBase(std::initializer_list<event::Field> fields) {
  std::vector<event::Field> out{field<std::string>("sessionID")};
  out.insert(out.end(), fields.begin(), fields.end());
  return out;
}

event::Field positiveField(std::string name) {
  event::Field result = field<int64_t>(name);
  const auto decode = result.decode;
  result.decode = [decode](const Json &value) -> Result<Json, DecodeError> {
    auto decoded = decode(value);
    if (!decoded) return decoded;
    if (decoded.value().get<int64_t>() <= 0)
      return Result<Json, DecodeError>::err(DecodeError{{Issue{"", "expected a positive integer"}}});
    return decoded;
  };
  return result;
}

event::Field nonNegativeField(std::string name) {
  event::Field result = field<int64_t>(name);
  const auto decode = result.decode;
  result.decode = [decode](const Json &value) -> Result<Json, DecodeError> {
    auto decoded = decode(value);
    if (!decoded) return decoded;
    if (decoded.value().get<int64_t>() < 0)
      return Result<Json, DecodeError>::err(DecodeError{{Issue{"", "expected a non-negative integer"}}});
    return decoded;
  };
  return result;
}

event::Field contentField(std::string name, bool optional) {
  event::Field result = optional ? optionalField<std::vector<lazycode::schema::tool::Content>>(name)
                                  : field<std::vector<lazycode::schema::tool::Content>>(name);
  const auto decode = result.decode;
  result.decode = [decode](const Json &value) -> Result<Json, DecodeError> {
    auto decoded = decode(value);
    if (!decoded) return decoded;
    if (decoded.value().is_array() && decoded.value().empty())
      return Result<Json, DecodeError>::err(DecodeError{{Issue{"", "expected at least one item"}}});
    return decoded;
  };
  return result;
}

event::Field toolBaseAssistant() { return field<std::string>("assistantMessageID"); }
event::Field toolBaseID() { return field<std::string>("id"); }

std::vector<event::Field> toolFields(std::initializer_list<event::Field> extra) {
  std::vector<event::Field> out = withBase({toolBaseAssistant(), toolBaseID()});
  out.insert(out.end(), extra.begin(), extra.end());
  return out;
}

}  // namespace

std::string_view toString(UsageSource value) {
  switch (value) {
    case UsageSource::title: return "title";
    case UsageSource::compaction: return "compaction";
    case UsageSource::generate: return "generate";
  }
  return "title";
}

std::string_view toString(InterruptedReason value) {
  switch (value) {
    case InterruptedReason::user: return "user";
    case InterruptedReason::shutdown: return "shutdown";
    case InterruptedReason::superseded: return "superseded";
    case InterruptedReason::inactivity: return "inactivity";
  }
  return "user";
}

std::string_view toString(StepFailedFinish) { return "content-filter"; }

const event::Definition &Created() {
  static const event::Definition definition = durableEvent(
      "session.created",
      withBase({field<std::string>("projectID"), field<location::Ref>("location"),
                optionalField<std::string>("subpath"), optionalField<std::string>("parentID"),
                field<std::string>("slug"), optionalField<std::string>("title"),
                optionalField<std::string>("agent"), optionalField<model::Ref>("model"),
                optionalField<session_metadata::SessionMetadata>("metadata"),
                optionalField<permission::Ruleset>("permissions"), field<std::string>("version")}));
  return definition;
}

const event::Definition &AgentSelected() {
  static const event::Definition definition =
      durableEvent("session.agent.selected", withBase({field<std::string>("agent"), optionalField<std::string>("previous")}));
  return definition;
}

const event::Definition &ModelSelected() {
  static const event::Definition definition =
      durableEvent("session.model.selected", withBase({field<model::Ref>("model"), optionalField<model::Ref>("previous")}));
  return definition;
}

const event::Definition &Moved() {
  static const event::Definition definition = durableEvent(
      "session.moved",
      withBase({field<location::Ref>("location"), field<std::string>("projectID"), optionalField<std::string>("subpath")}));
  return definition;
}

const event::Definition &Renamed() {
  static const event::Definition definition =
      durableEvent("session.renamed", withBase({field<std::string>("title")}));
  return definition;
}

const event::Definition &MetadataUpdated() {
  static const event::Definition definition =
      durableEvent("session.metadata.updated", withBase({field<session_metadata::SessionMetadata>("metadata")}));
  return definition;
}

const event::Definition &Permissions() {
  static const event::Definition definition =
      durableEvent("session.permissions", withBase({field<permission::Ruleset>("permissions")}));
  return definition;
}

const event::Definition &Viewed() {
  static const event::Definition definition =
      durableEvent("session.viewed", withBase({field<double>("idle")}));
  return definition;
}

const event::Definition &Archived() {
  static const event::Definition definition = durableEvent("session.archived", withBase({}));
  return definition;
}

const event::Definition &Unarchived() {
  static const event::Definition definition = durableEvent("session.unarchived", withBase({}));
  return definition;
}

const event::Definition &MessageContentUpdated() {
  static const event::Definition definition = durableEvent(
      "session.message.content.updated",
      withBase({field<std::string>("messageID"), field<std::vector<session_message::AssistantContent>>("content")}));
  return definition;
}

const event::Definition &UsageRecorded() {
  static const event::Definition definition = durableEvent(
      "session.usage.recorded",
      withBase({field<UsageSource>("source"), field<money::USD>("cost"), field<token_usage::Info>("tokens")}));
  return definition;
}

const event::Definition &UsageUpdated() {
  static const event::Definition definition = ephemeralEvent(
      "session.usage.updated",
      withBase({field<money::USD>("cost"), field<token_usage::Info>("tokens")}));
  return definition;
}

const event::Definition &Deleted() {
  static const event::Definition definition = durableEvent("session.deleted", withBase({}), 2);
  return definition;
}

const event::Definition &Forked() {
  static const event::Definition definition = durableEvent(
      "session.forked",
      withBase({field<std::string>("parentID"), field<session_fork::Boundary>("boundary"),
                optionalField<instruction::Values>("instructions"),
                optionalField<instruction_entry::Snapshot>("instructionEntries")}),
      2);
  return definition;
}

const event::Definition &InboxDelivered() {
  static const event::Definition definition =
      durableEvent("session.inbox.delivered", withBase({field<std::string>("inboxID")}));
  return definition;
}

const event::Definition &InboxEnqueued() {
  static const event::Definition definition = durableEvent(
      "session.inbox.enqueued",
      withBase({field<std::string>("inboxID"), field<session_inbox::Item>("item")}));
  return definition;
}

const event::Definition &InboxCancelled() {
  static const event::Definition definition =
      durableEvent("session.inbox.cancelled", withBase({field<std::string>("inboxID")}));
  return definition;
}

const event::Definition &InboxDeliveryChanged() {
  static const event::Definition definition = durableEvent(
      "session.inbox.delivery.changed",
      withBase({field<std::string>("inboxID"), field<session_inbox::Delivery>("delivery")}));
  return definition;
}

const event::Definition &InstructionsUpdated() {
  static const event::Definition definition = durableEvent(
      "session.instructions.updated",
      withBase({field<instruction::Delta>("delta"), optionalField<std::string>("text")}), 2);
  return definition;
}

const event::Definition &Synthetic() {
  static const event::Definition definition = durableEvent(
      "session.synthetic",
      withBase({field<std::string>("text"), optionalField<std::string>("description"),
                optionalField<std::map<std::string, Json>>("metadata")}));
  return definition;
}

const event::Definition &RetryScheduled() {
  static const event::Definition definition = durableEvent(
      "session.retry.scheduled",
      withBase({field<std::string>("assistantMessageID"), positiveField("attempt"), nonNegativeField("at"),
                field<session_error::Error>("error")}));
  return definition;
}

namespace execution {

const event::Definition &Started() {
  static const event::Definition definition = durableEvent("session.execution.started", withBase({}));
  return definition;
}

const event::Definition &Succeeded() {
  static const event::Definition definition = durableEvent("session.execution.succeeded", withBase({}));
  return definition;
}

const event::Definition &Failed() {
  static const event::Definition definition =
      durableEvent("session.execution.failed", withBase({field<session_error::Error>("error")}));
  return definition;
}

const event::Definition &Interrupted() {
  static const event::Definition definition = durableEvent(
      "session.execution.interrupted", withBase({field<InterruptedReason>("reason")}));
  return definition;
}

}  // namespace execution

namespace skill {

const event::Definition &Activated() {
  static const event::Definition definition = durableEvent(
      "session.skill.activated",
      withBase({field<lazycode::schema::skill::ID>("id"), field<lazycode::schema::skill::Name>("name"), field<std::string>("text")}));
  return definition;
}

}  // namespace skill

namespace shell {

const event::Definition &Started() {
  static const event::Definition definition =
      durableEvent("session.shell.started", withBase({field<lazycode::schema::shell::Info>("shell")}));
  return definition;
}

const event::Definition &Ended() {
  static const event::Definition definition = durableEvent(
      "session.shell.ended", withBase({field<lazycode::schema::shell::Info>("shell"), field<lazycode::schema::shell::Output>("output")}));
  return definition;
}

}  // namespace shell

namespace step {

const event::Definition &Started() {
  static const event::Definition definition = durableEvent(
      "session.step.started",
      withBase({field<std::string>("assistantMessageID"), field<std::string>("agent"), field<model::Ref>("model"),
                optionalField<credential::ID>("credentialID"), optionalField<snapshot::ID>("snapshot"),
                nonNegativeField("started")}));
  return definition;
}

const event::Definition &FirstToken() {
  static const event::Definition definition = durableEvent(
      "session.step.first-token", withBase({field<std::string>("assistantMessageID")}));
  return definition;
}

const event::Definition &Streamed() {
  static const event::Definition definition =
      durableEvent("session.step.streamed", withBase({field<std::string>("assistantMessageID")}));
  return definition;
}

const event::Definition &Ended() {
  static const event::Definition definition = durableEvent(
      "session.step.ended",
      withBase({field<std::string>("assistantMessageID"), field<llm::FinishReason>("finish"),
                optionalField<std::string>("rawFinish"), optionalField<session_message::Native>("native"),
                field<money::USD>("cost"), field<token_usage::Info>("tokens"),
                optionalField<snapshot::ID>("snapshot"),
                optionalField<std::vector<std::string>>("files")}));
  return definition;
}

const event::Definition &Failed() {
  static const event::Definition definition = durableEvent(
      "session.step.failed",
      withBase({field<std::string>("assistantMessageID"), field<session_error::Error>("error"),
                optionalField<StepFailedFinish>("finish"), optionalField<std::string>("rawFinish"),
                optionalField<session_message::Native>("native"), optionalField<money::USD>("cost"),
                optionalField<token_usage::Info>("tokens"), optionalField<snapshot::ID>("snapshot"),
                optionalField<std::vector<std::string>>("files")}));
  return definition;
}

}  // namespace step

namespace text {

const event::Definition &Started() {
  static const event::Definition definition = durableEvent(
      "session.text.started",
      withBase({field<std::string>("assistantMessageID"), nonNegativeField("ordinal")}));
  return definition;
}

const event::Definition &Delta() {
  static const event::Definition definition = ephemeralEvent(
      "session.text.delta",
      withBase({field<std::string>("assistantMessageID"), nonNegativeField("ordinal"), field<std::string>("delta")}));
  return definition;
}

const event::Definition &Ended() {
  static const event::Definition definition = durableEvent(
      "session.text.ended",
      withBase({field<std::string>("assistantMessageID"), nonNegativeField("ordinal"), field<std::string>("text"),
                optionalField<session_message::Native>("native")}));
  return definition;
}

}  // namespace text

namespace reasoning {

const event::Definition &Started() {
  static const event::Definition definition = durableEvent(
      "session.reasoning.started",
      withBase({field<std::string>("assistantMessageID"), nonNegativeField("ordinal"),
                optionalField<session_message::Native>("native")}));
  return definition;
}

const event::Definition &Delta() {
  static const event::Definition definition = ephemeralEvent(
      "session.reasoning.delta",
      withBase({field<std::string>("assistantMessageID"), nonNegativeField("ordinal"), field<std::string>("delta")}));
  return definition;
}

const event::Definition &Ended() {
  static const event::Definition definition = durableEvent(
      "session.reasoning.ended",
      withBase({field<std::string>("assistantMessageID"), nonNegativeField("ordinal"), field<std::string>("text"),
                optionalField<session_message::Native>("native")}));
  return definition;
}

}  // namespace reasoning

namespace tool {

namespace input {

const event::Definition &Started() {
  static const event::Definition definition =
      durableEvent("session.tool.input.started", toolFields({field<std::string>("name")}));
  return definition;
}

const event::Definition &Delta() {
  static const event::Definition definition =
      ephemeralEvent("session.tool.input.delta", toolFields({field<std::string>("delta")}));
  return definition;
}

const event::Definition &Ended() {
  static const event::Definition definition =
      durableEvent("session.tool.input.ended", toolFields({field<std::string>("text")}));
  return definition;
}

}  // namespace input

const event::Definition &Called() {
  static const event::Definition definition = durableEvent(
      "session.tool.called",
      toolFields({field<std::map<std::string, Json>>("input"), field<bool>("executed"),
                  optionalField<session_message::Native>("native")}));
  return definition;
}

const event::Definition &Durable() {
  static const event::Definition definition =
      durableEvent("session.tool.durable", toolFields({field<Json>("data")}));
  return definition;
}

const event::Definition &Progress() {
  static const event::Definition definition = ephemeralEvent(
      "session.tool.progress", toolFields({field<std::map<std::string, Json>>("metadata")}));
  return definition;
}

const event::Definition &Success() {
  static const event::Definition definition = durableEvent(
      "session.tool.success",
      toolFields({contentField("content", false), optionalField<std::map<std::string, Json>>("metadata"),
                  field<bool>("executed"), optionalField<session_message::Native>("native")}),
      2);
  return definition;
}

const event::Definition &Failed() {
  static const event::Definition definition = durableEvent(
      "session.tool.failed",
      toolFields({field<session_error::Error>("error"), contentField("content", true),
                  optionalField<std::map<std::string, Json>>("metadata"), field<bool>("executed"),
                  optionalField<session_message::Native>("native")}),
      2);
  return definition;
}

}  // namespace tool

namespace compaction {

const event::Definition &Started() {
  static const event::Definition definition = durableEvent(
      "session.compaction.started",
      withBase({field<session_message::CompactionReason>("reason"), optionalField<std::string>("inputID")}));
  return definition;
}

const event::Definition &Delta() {
  static const event::Definition definition =
      ephemeralEvent("session.compaction.delta", withBase({field<std::string>("text")}));
  return definition;
}

const event::Definition &Ended() {
  static const event::Definition definition = durableEvent(
      "session.compaction.ended",
      withBase({field<session_message::CompactionReason>("reason"), optionalField<model::Ref>("model"),
                optionalField<credential::ID>("credentialID"), optionalField<session_message::Native>("native"),
                field<std::string>("text"), optionalField<money::USD>("cost"),
                optionalField<token_usage::Info>("tokens")}));
  return definition;
}

const event::Definition &Failed() {
  static const event::Definition definition = durableEvent(
      "session.compaction.failed",
      withBase({field<session_message::CompactionReason>("reason"), field<session_error::Error>("error"),
                optionalField<std::string>("inputID"), optionalField<money::USD>("cost"),
                optionalField<token_usage::Info>("tokens")}));
  return definition;
}

}  // namespace compaction

namespace revert_event {

const event::Definition &Staged() {
  static const event::Definition definition =
      durableEvent("session.revert.staged", withBase({field<session_revert::Revert>("revert")}));
  return definition;
}

const event::Definition &Cleared() {
  static const event::Definition definition = durableEvent("session.revert.cleared", withBase({}));
  return definition;
}

const event::Definition &Committed() {
  static const event::Definition definition =
      durableEvent("session.revert.committed", withBase({field<std::string>("to")}));
  return definition;
}

}  // namespace revert_event

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({
      Created(), AgentSelected(), ModelSelected(), Moved(), Renamed(), MetadataUpdated(), Permissions(), Viewed(),
      Archived(), Unarchived(), UsageUpdated(), Deleted(), Forked(), InboxDelivered(), InboxEnqueued(),
      InboxCancelled(), InboxDeliveryChanged(), execution::Started(), execution::Succeeded(), execution::Failed(),
      execution::Interrupted(), InstructionsUpdated(), Synthetic(), skill::Activated(), shell::Started(),
      shell::Ended(), step::Started(), step::FirstToken(), step::Streamed(), step::Ended(), step::Failed(),
      text::Started(), text::Delta(), text::Ended(), reasoning::Started(), reasoning::Delta(), reasoning::Ended(),
      tool::input::Started(), tool::input::Delta(), tool::input::Ended(), tool::Called(), tool::Durable(),
      tool::Progress(), tool::Success(), tool::Failed(), RetryScheduled(), compaction::Started(),
      compaction::Delta(), compaction::Ended(), compaction::Failed(), revert_event::Staged(), revert_event::Cleared(),
      revert_event::Committed(),
  });
  return definitions;
}

const std::vector<event::Definition> &DurableDefinitions() {
  static const std::vector<event::Definition> definitions = [] {
    std::vector<event::Definition> out;
    for (const auto &definition : Definitions()) {
      if (definition.durability() == event::Durability::durable) out.push_back(definition);
    }
    out.push_back(UsageRecorded());
    out.push_back(MessageContentUpdated());
    return event::inventory(std::move(out));
  }();
  return definitions;
}

const std::vector<event::Definition> &EphemeralDefinitions() {
  static const std::vector<event::Definition> definitions = [] {
    std::vector<event::Definition> out;
    for (const auto &definition : Definitions()) {
      if (definition.durability() != event::Durability::durable) out.push_back(definition);
    }
    return event::inventory(std::move(out));
  }();
  return definitions;
}

}  // namespace lazycode::schema::session_event

namespace lazycode::schema {
namespace se = session_event;

se::UsageSource Codec<se::UsageSource>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "title") return se::UsageSource::title;
  if (text == "compaction") return se::UsageSource::compaction;
  if (text == "generate") return se::UsageSource::generate;
  detail::mismatch("a usage source", value);
}

Json Codec<se::UsageSource>::encode(se::UsageSource value) { return std::string(se::toString(value)); }

se::InterruptedReason Codec<se::InterruptedReason>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "user") return se::InterruptedReason::user;
  if (text == "shutdown") return se::InterruptedReason::shutdown;
  if (text == "superseded") return se::InterruptedReason::superseded;
  if (text == "inactivity") return se::InterruptedReason::inactivity;
  detail::mismatch("an interruption reason", value);
}

Json Codec<se::InterruptedReason>::encode(se::InterruptedReason value) { return std::string(se::toString(value)); }

se::StepFailedFinish Codec<se::StepFailedFinish>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "content-filter") return se::StepFailedFinish::contentFilter;
  detail::mismatch("a content-filter finish", value);
}

Json Codec<se::StepFailedFinish>::encode(se::StepFailedFinish value) { return std::string(se::toString(value)); }

}  // namespace lazycode::schema
