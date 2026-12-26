#include "schema/config_observers.hpp"

#include <cstddef>
#include <type_traits>
#include <utility>

#include "util/media.hpp"

namespace lazycode::schema::config_observers {

namespace {

const config::Info *infoOf(const config::integration::Entry &entry) {
  if (const auto *document = std::get_if<config::Document>(&entry)) return &document->info;
  if (const auto *document = std::get_if<config::integration::Document>(&entry)) return &document->info;
  if (const auto *document = std::get_if<config::integration::WellKnownDocument>(&entry)) return &document->info;
  return nullptr;
}

bool isIntegrationDocument(const config::integration::Entry &entry) {
  return std::holds_alternative<config::integration::Document>(entry);
}

enum class LayerKey { media, compaction };

// upstream layers(entries, key): an integration document is kept only when it
// is the last document setting the key; all other entries pass through.
std::vector<const config::integration::Entry *> layers(const std::vector<config::integration::Entry> &entries,
                                                      LayerKey key) {
  std::ptrdiff_t last = -1;
  for (size_t index = 0; index < entries.size(); index++) {
    const config::Info *info = infoOf(entries[index]);
    if (!info) continue;
    const bool present = key == LayerKey::media ? info->media.has_value() : info->compaction.has_value();
    if (present) last = static_cast<std::ptrdiff_t>(index);
  }
  std::vector<const config::integration::Entry *> out;
  for (size_t index = 0; index < entries.size(); index++) {
    if (!isIntegrationDocument(entries[index]) || static_cast<std::ptrdiff_t>(index) == last) {
      out.push_back(&entries[index]);
    }
  }
  return out;
}

}  // namespace

std::vector<ImageConfigure> image(const std::vector<config::integration::Entry> &entries) {
  std::vector<ImageConfigure> out;
  for (const config::integration::Entry *entry : layers(entries, LayerKey::media)) {
    const config::Info *info = infoOf(*entry);
    if (!info || !info->media || !info->media->image) continue;
    out.push_back(*info->media->image);
  }
  return out;
}

std::vector<CompactionConfigure> compaction(const std::vector<config::integration::Entry> &entries) {
  std::vector<CompactionConfigure> out;
  for (const config::integration::Entry *entry : layers(entries, LayerKey::compaction)) {
    const config::Info *info = infoOf(*entry);
    if (!info || !info->compaction) continue;
    const auto &configured = *info->compaction;
    CompactionConfigure configure;
    configure.auto_ = configured.auto_;
    configure.background = configured.background;
    configure.buffer = configured.buffer;
    if (configured.keep && configured.keep->tokens) configure.keep = configured.keep->tokens;
    out.push_back(std::move(configure));
  }
  return out;
}

std::optional<config::tool_output::Info> toolOutput(const std::vector<config::integration::Entry> &entries) {
  for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
    const config::Info *info = infoOf(*it);
    if (info && info->tool_output) return *info->tool_output;
  }
  return std::nullopt;
}

std::optional<bool> snapshot(const std::vector<config::integration::Entry> &entries) {
  for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
    const config::Info *info = infoOf(*it);
    if (info && info->snapshots) return std::optional<bool>(*info->snapshots);
  }
  return std::nullopt;
}

std::optional<std::string> shell(const std::vector<config::integration::Entry> &entries) {
  for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
    const config::Info *info = infoOf(*it);
    if (!info || !info->shell) continue;
    if (info->shell->empty()) return std::nullopt;
    return *info->shell;
  }
  return std::nullopt;
}

std::optional<WebSearchDefault> websearch(const std::vector<config::integration::Entry> &entries) {
  for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
    const config::Info *info = infoOf(*it);
    if (!info || !info->websearch) continue;
    return std::visit(
        [](const auto &selection) -> WebSearchDefault {
          using T = std::decay_t<decltype(selection)>;
          if constexpr (std::is_same_v<T, bool>) {
            return selection;
          } else {
            return selection.provider;
          }
        },
        *info->websearch);
  }
  return std::nullopt;
}

std::vector<std::vector<std::string>> locationWatcher(
    const std::vector<config::integration::Entry> &entries) {
  std::vector<std::vector<std::string>> out;
  for (const config::integration::Entry &entry : entries) {
    const config::Info *info = infoOf(entry);
    if (info && info->watcher && info->watcher->ignore) out.push_back(*info->watcher->ignore);
  }
  return out;
}

std::vector<std::string> worktree(const std::vector<config::integration::Entry> &entries,
                                  const std::string &home, const std::string &projectCanonical) {
  static const util::media::PathFlavor flavor(false);
  std::vector<std::string> out;
  for (const config::integration::Entry &entry : entries) {
    const config::Info *info = infoOf(entry);
    if (!info || !info->worktree) continue;
    const std::string &directory = info->worktree->directory;
    out.push_back(directory.starts_with("~/") ? flavor.join({home, directory.substr(2)})
                                               : flavor.resolve(projectCanonical, directory));
  }
  return out;
}

}  // namespace lazycode::schema::config_observers
