#include "schema/space.hpp"

#include "util/js_text.hpp"

namespace lazycode::schema::space {

bool isValidName(std::string_view value) {
  if (value.empty() || value.size() > 128) return false;
  for (const char letter : value) {
    const bool ok = (letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z') ||
                    (letter >= '0' && letter <= '9') || letter == '.' || letter == '_' || letter == '-';
    if (!ok) return false;
  }
  return true;
}

bool isValidKey(std::string_view value) {
  const int64_t length = util::jsLength(value);
  return length >= 1 && length <= 1024;
}

namespace events {

using event::field;

const event::Definition &Resync() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "experimental.space.resync",
      .schema = {field<std::string>("space")},
  });
  return definition;
}

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "experimental.space.updated",
      .schema =
          {field<std::string>("space"), field<std::string>("key"), field<std::string>("value"),
           field<int64_t>("revision")},
  });
  return definition;
}

const event::Definition &Deleted() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "experimental.space.deleted",
      .schema = {field<std::string>("space"), field<std::string>("key"), field<int64_t>("revision")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Resync(), Updated(), Deleted()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::space

namespace lazycode::schema {
namespace sp = space;

namespace {

sp::Entry decodeEntry(const Json &value) {
  ObjectDecoder fields(value);
  sp::Entry out;
  out.key = fields.required<std::string>("key");
  if (!sp::isValidKey(out.key)) fields.fail("key", "expected a key of 1 to 1024 characters");
  out.value = fields.required<std::string>("value");
  return out;
}

Json encodeEntry(const sp::Entry &value) { return Json{{"key", value.key}, {"value", value.value}}; }

void decodePage(ObjectDecoder &fields, sp::Name &space, sp::Epoch &epoch, sp::Revision &revision,
                std::vector<sp::Entry> &entries, sp::Cursor &cursor, std::optional<sp::Cursor> &next) {
  space = fields.required<std::string>("space");
  if (!sp::isValidName(space)) fields.fail("space", "expected a space name");
  epoch = fields.required<std::string>("epoch");
  revision = fields.required<int64_t>("revision");
  if (revision < 0) fields.fail("revision", "expected a non-negative integer");
  if (!fields.has("entries")) fields.fail("entries", "missing required property");
  for (const Json &entry : fields.value().at("entries")) entries.push_back(decodeEntry(entry));
  cursor = fields.required<std::string>("cursor");
  next = fields.optional<std::string>("next");
}

Json encodePage(Json out, const sp::Name &space, const sp::Epoch &epoch, sp::Revision revision,
                const std::vector<sp::Entry> &entries, const sp::Cursor &cursor, const std::optional<sp::Cursor> &next) {
  out["space"] = space;
  out["epoch"] = epoch;
  out["revision"] = revision;
  Json list = Json::array();
  for (const auto &entry : entries) list.push_back(encodeEntry(entry));
  out["entries"] = std::move(list);
  out["cursor"] = cursor;
  put(out, "next", next);
  return out;
}

}  // namespace

sp::Page Codec<sp::Page>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "snapshot") {
    sp::Snapshot out;
    decodePage(fields, out.space, out.epoch, out.revision, out.entries, out.cursor, out.next);
    return out;
  }
  if (type == "delta") {
    sp::Delta out;
    decodePage(fields, out.space, out.epoch, out.revision, out.entries, out.cursor, out.next);
    out.deleted = fields.required<std::vector<std::string>>("deleted");
    return out;
  }
  fields.fail("type", "unknown space page type");
}

Json Codec<sp::Page>::encode(const sp::Page &value) {
  return std::visit(
      [](const auto &page) {
        using T = std::decay_t<decltype(page)>;
        Json out = Json::object();
        if constexpr (std::is_same_v<T, sp::Snapshot>) {
          out["type"] = "snapshot";
          return encodePage(std::move(out), page.space, page.epoch, page.revision, page.entries, page.cursor, page.next);
        } else {
          out["type"] = "delta";
          Json encoded = encodePage(std::move(out), page.space, page.epoch, page.revision, page.entries, page.cursor, page.next);
          encoded["deleted"] = page.deleted;
          return encoded;
        }
      },
      value);
}

}  // namespace lazycode::schema
