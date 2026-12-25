#include "schema/provider_configured.hpp"

#include <cctype>
#include <optional>
#include <string>
#include <utility>

namespace lazycode::schema::provider_configured {

namespace {

// Object.fromEntries(new Set([...Object.keys(base), ...Object.keys(overlay)]))
// with recursive merge for objects: overlay's value wins otherwise.
Json mergeRecord(const Json &base, const Json &overlay) {
  Json out = Json::object();
  for (const auto &[key, value] : base.items()) out[key] = value;
  for (const auto &[key, right] : overlay.items()) {
    const auto found = out.find(key);
    if (found != out.end() && found->is_object() && right.is_object()) {
      *found = mergeRecord(*found, right);
    } else {
      out[key] = right;
    }
  }
  return out;
}

std::string lowerAscii(const std::string &value) {
  std::string out = value;
  for (char &character : out) {
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
  }
  return out;
}

// Provider.mergeHeaders: later entries win case-insensitively and keep their
// own casing.
std::optional<std::map<std::string, std::string>> mergeHeaders(
    const std::optional<std::map<std::string, std::string>> &base,
    const std::optional<std::map<std::string, std::string>> &overlay) {
  if (!base) return overlay;
  if (!overlay) return base;
  std::vector<std::pair<std::string, std::string>> entries;
  std::map<std::string, std::size_t> index;
  const auto apply = [&](const std::map<std::string, std::string> &headers) {
    for (const auto &[key, value] : headers) {
      const std::string lower = lowerAscii(key);
      const auto found = index.find(lower);
      if (found == index.end()) {
        index[lower] = entries.size();
        entries.emplace_back(key, value);
      } else {
        entries[found->second] = {key, value};
      }
    }
  };
  apply(*base);
  apply(*overlay);
  std::map<std::string, std::string> out;
  for (const auto &[key, value] : entries) out[key] = value;
  return out;
}

const config::provider::Info *providerInfo(const config::Document &document, const std::string &id) {
  if (!document.info.providers) return nullptr;
  const auto found = document.info.providers->find(id);
  if (found == document.info.providers->end()) return nullptr;
  return &found->second;
}

}  // namespace

std::optional<provider::Settings> foldSettings(const std::vector<config::Entry> &entries, const std::string &id,
                                               const std::optional<provider::Settings> &initial) {
  std::optional<Json> settings;
  if (initial) settings = encodeValue(*initial);
  for (const config::Entry &entry : entries) {
    const auto *document = std::get_if<config::Document>(&entry);
    if (!document) continue;
    const auto *info = providerInfo(*document, id);
    if (!info || !info->settings) continue;
    const Json overlay = encodeValue(*info->settings);
    if (!settings) {
      settings = overlay;
    } else {
      settings = mergeRecord(*settings, overlay);
    }
  }
  if (!settings) return std::nullopt;
  return decodeValue<provider::Settings>(*settings);
}

std::optional<std::string> configuredAPIKey(const std::optional<provider::Settings> &settings) {
  if (!settings) return std::nullopt;
  const auto found = settings->rest.find("apiKey");
  if (found == settings->rest.end() || !found->second.is_string()) return std::nullopt;
  const std::string value = found->second.get<std::string>();
  if (value.empty()) return std::nullopt;
  return value;
}

FoldedProvider foldProvider(const std::vector<config::Entry> &entries, const std::string &id) {
  std::vector<const config::provider::Info *> items;
  for (const config::Entry &entry : entries) {
    const auto *document = std::get_if<config::Document>(&entry);
    if (!document) continue;
    const auto *info = providerInfo(*document, id);
    if (info) items.push_back(info);
  }

  FoldedProvider out;
  out.settings = foldSettings(entries, id);
  for (const auto *item : items) {
    out.headers = mergeHeaders(out.headers, item->headers);
    if (item->env) out.env.insert(out.env.end(), item->env->begin(), item->env->end());
    if (item->canonical) out.canonical = item->canonical;
    if (item->discovery) out.discovery = item->discovery;
    if (item->identity && !item->identity->empty()) out.identity = item->identity;
    if (item->package) out.package = item->package;
  }
  return out;
}

}  // namespace lazycode::schema::provider_configured
