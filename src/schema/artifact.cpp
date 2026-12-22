#include "schema/artifact.hpp"

#include <cctype>

#include "schema/identifier.hpp"

namespace lazycode::schema::artifact {
namespace {

std::string trimAscii(std::string_view text) {
  size_t start = 0;
  size_t end = text.size();
  while (start < end && std::isspace(static_cast<unsigned char>(text[start]))) start++;
  while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1]))) end--;
  return std::string(text.substr(start, end - start));
}

}  // namespace

bool isValidID(std::string_view value) { return value.starts_with("art_"); }

ID createID() { return "art_" + identifier::ascending(); }

std::optional<ProviderID> decodeProviderID(std::string_view value) {
  std::string trimmed = trimAscii(value);
  if (trimmed.empty()) return std::nullopt;
  return trimmed;
}

std::string_view toString(Capability value) {
  switch (value) {
    case Capability::static_: return "static";
    case Capability::spa: return "spa";
    case Capability::serverCode: return "server-code";
    case Capability::sqlite: return "sqlite";
    case Capability::kv: return "kv";
    case Capability::blob: return "blob";
    case Capability::cron: return "cron";
    case Capability::durableObjects: return "durable-objects";
  }
  return "static";
}

std::optional<Capability> capabilityFromString(std::string_view value) {
  if (value == "static") return Capability::static_;
  if (value == "spa") return Capability::spa;
  if (value == "server-code") return Capability::serverCode;
  if (value == "sqlite") return Capability::sqlite;
  if (value == "kv") return Capability::kv;
  if (value == "blob") return Capability::blob;
  if (value == "cron") return Capability::cron;
  if (value == "durable-objects") return Capability::durableObjects;
  return std::nullopt;
}

std::string_view toString(Visibility value) {
  switch (value) {
    case Visibility::local: return "local";
    case Visibility::private_: return "private";
    case Visibility::public_: return "public";
  }
  return "private";
}

std::optional<Visibility> visibilityFromString(std::string_view value) {
  if (value == "local") return Visibility::local;
  if (value == "private") return Visibility::private_;
  if (value == "public") return Visibility::public_;
  return std::nullopt;
}

std::string_view toString(BindingKind value) {
  switch (value) {
    case BindingKind::sqlite: return "sqlite";
    case BindingKind::kv: return "kv";
    case BindingKind::blob: return "blob";
  }
  return "sqlite";
}

std::optional<BindingKind> bindingKindFromString(std::string_view value) {
  if (value == "sqlite") return BindingKind::sqlite;
  if (value == "kv") return BindingKind::kv;
  if (value == "blob") return BindingKind::blob;
  return std::nullopt;
}

namespace events {

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{.type = "artifact.updated"});
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Updated()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::artifact

namespace lazycode::schema {
namespace art = artifact;

art::Capability Codec<art::Capability>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = art::capabilityFromString(text);
  if (!parsed) detail::mismatch("an artifact capability", value);
  return *parsed;
}

Json Codec<art::Capability>::encode(art::Capability value) { return std::string(art::toString(value)); }

art::Visibility Codec<art::Visibility>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = art::visibilityFromString(text);
  if (!parsed) detail::mismatch("an artifact visibility", value);
  return *parsed;
}

Json Codec<art::Visibility>::encode(art::Visibility value) { return std::string(art::toString(value)); }

art::Provider Codec<art::Provider>::decode(const Json &value) {
  ObjectDecoder fields(value);
  art::Provider out;
  const std::string id = fields.required<std::string>("id");
  const auto providerID = art::decodeProviderID(id);
  if (!providerID) fields.fail("id", "expected a non-empty provider id");
  out.id = *providerID;
  out.name = fields.required<std::string>("name");
  out.capabilities = fields.required<std::vector<art::Capability>>("capabilities");
  out.audiences = fields.required<std::vector<art::Visibility>>("audiences");
  out.defaultAudience = fields.required<art::Visibility>("defaultAudience");
  out.default_ = fields.required<bool>("default");
  return out;
}

Json Codec<art::Provider>::encode(const art::Provider &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["name"] = value.name;
  out["capabilities"] = encodeValue(value.capabilities);
  out["audiences"] = encodeValue(value.audiences);
  out["defaultAudience"] = art::toString(value.defaultAudience);
  out["default"] = value.default_;
  return out;
}

art::Binding Codec<art::Binding>::decode(const Json &value) {
  ObjectDecoder fields(value);
  art::Binding out;
  out.name = fields.required<std::string>("name");
  const std::string kind = fields.required<std::string>("kind");
  const auto parsed = art::bindingKindFromString(kind);
  if (!parsed) fields.fail("kind", "unknown binding kind");
  out.kind = *parsed;
  out.migrations = fields.optional<std::vector<std::string>>("migrations");
  return out;
}

Json Codec<art::Binding>::encode(const art::Binding &value) {
  Json out = Json::object();
  out["name"] = value.name;
  out["kind"] = art::toString(value.kind);
  put(out, "migrations", value.migrations);
  return out;
}

art::Cron Codec<art::Cron>::decode(const Json &value) {
  ObjectDecoder fields(value);
  art::Cron out;
  out.schedule = fields.required<std::string>("schedule");
  out.path = fields.optional<std::string>("path");
  return out;
}

Json Codec<art::Cron>::encode(const art::Cron &value) {
  Json out = Json::object();
  out["schedule"] = value.schedule;
  put(out, "path", value.path);
  return out;
}

art::Manifest Codec<art::Manifest>::decode(const Json &value) {
  ObjectDecoder fields(value);
  art::Manifest out;
  out.assets = fields.optional<std::string>("assets");
  out.spa = fields.required<bool>("spa");
  out.server = fields.optional<std::string>("server");
  out.bindings = fields.required<std::vector<art::Binding>>("bindings");
  out.crons = fields.required<std::vector<art::Cron>>("crons");
  return out;
}

Json Codec<art::Manifest>::encode(const art::Manifest &value) {
  Json out = Json::object();
  put(out, "assets", value.assets);
  out["spa"] = value.spa;
  put(out, "server", value.server);
  out["bindings"] = encodeValue(value.bindings);
  out["crons"] = encodeValue(value.crons);
  return out;
}

art::Time Codec<art::Time>::decode(const Json &value) {
  ObjectDecoder fields(value);
  art::Time out;
  out.created = fields.required<double>("created");
  out.updated = fields.required<double>("updated");
  return out;
}

Json Codec<art::Time>::encode(const art::Time &value) {
  Json out = Json::object();
  out["created"] = value.created;
  out["updated"] = value.updated;
  return out;
}

art::Info Codec<art::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  art::Info out;
  out.id = fields.required<std::string>("id");
  if (!art::isValidID(out.id)) fields.fail("id", "expected an art artifact id");
  const auto provider = art::decodeProviderID(fields.required<std::string>("provider"));
  if (!provider) fields.fail("provider", "expected a non-empty provider id");
  out.provider = *provider;
  const auto sessionID = fields.optional<std::string>("sessionID");
  if (sessionID) {
    if (!session_id::isValid(*sessionID)) fields.fail("sessionID", "expected a ses session id");
    out.sessionID = *sessionID;
  }
  out.title = fields.required<std::string>("title");
  out.entry = fields.required<std::string>("entry");
  out.url = fields.required<std::string>("url");
  out.visibility = fields.optional<art::Visibility>("visibility");
  out.time = fields.required<art::Time>("time");
  return out;
}

Json Codec<art::Info>::encode(const art::Info &value) {
  Json out = Json::object();
  out["id"] = value.id;
  out["provider"] = value.provider;
  put(out, "sessionID", value.sessionID);
  out["title"] = value.title;
  out["entry"] = value.entry;
  out["url"] = value.url;
  put(out, "visibility", value.visibility);
  out["time"] = encodeValue(value.time);
  return out;
}

art::Content Codec<art::Content>::decode(const Json &value) {
  ObjectDecoder fields(value);
  art::Content out;
  out.info = fields.required<art::Info>("info");
  out.files = fields.required<std::map<std::string, std::string>>("files");
  out.omitted = fields.required<std::map<std::string, double>>("omitted");
  const std::string source = fields.required<std::string>("source");
  if (source != "live" && source != "snapshot") fields.fail("source", "unknown content source");
  out.live = source == "live";
  return out;
}

Json Codec<art::Content>::encode(const art::Content &value) {
  Json out = Json::object();
  out["info"] = encodeValue(value.info);
  out["files"] = encodeValue(value.files);
  out["omitted"] = encodeValue(value.omitted);
  out["source"] = value.live ? "live" : "snapshot";
  return out;
}

art::CreateInput Codec<art::CreateInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  art::CreateInput out;
  out.title = fields.required<std::string>("title");
  out.files = fields.required<std::map<std::string, std::string>>("files");
  out.entry = fields.optional<std::string>("entry");
  const auto provider = fields.optional<std::string>("provider");
  if (provider) {
    const auto decoded = art::decodeProviderID(*provider);
    if (!decoded) fields.fail("provider", "expected a non-empty provider id");
    out.provider = *decoded;
  }
  out.visibility = fields.optional<art::Visibility>("visibility");
  const auto sessionID = fields.optional<std::string>("sessionID");
  if (sessionID) {
    if (!session_id::isValid(*sessionID)) fields.fail("sessionID", "expected a ses session id");
    out.sessionID = *sessionID;
  }
  return out;
}

Json Codec<art::CreateInput>::encode(const art::CreateInput &value) {
  Json out = Json::object();
  out["title"] = value.title;
  out["files"] = encodeValue(value.files);
  put(out, "entry", value.entry);
  put(out, "provider", value.provider);
  put(out, "visibility", value.visibility);
  put(out, "sessionID", value.sessionID);
  return out;
}

art::UpdateInput Codec<art::UpdateInput>::decode(const Json &value) {
  ObjectDecoder fields(value);
  art::UpdateInput out;
  out.title = fields.optional<std::string>("title");
  out.files = fields.required<std::map<std::string, std::string>>("files");
  out.entry = fields.optional<std::string>("entry");
  const auto sessionID = fields.optional<std::string>("sessionID");
  if (sessionID) {
    if (!session_id::isValid(*sessionID)) fields.fail("sessionID", "expected a ses session id");
    out.sessionID = *sessionID;
  }
  return out;
}

Json Codec<art::UpdateInput>::encode(const art::UpdateInput &value) {
  Json out = Json::object();
  put(out, "title", value.title);
  out["files"] = encodeValue(value.files);
  put(out, "entry", value.entry);
  put(out, "sessionID", value.sessionID);
  return out;
}

}  // namespace lazycode::schema
