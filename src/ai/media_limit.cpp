#include "ai/media_limit.hpp"

#include <algorithm>
#include <limits>
#include <regex>
#include <utility>

namespace lazycode::ai::media_limit {
namespace {

const std::vector<std::pair<MediaKind, std::regex>> &kindPatterns() {
  static const std::vector<std::pair<MediaKind, std::regex>> patterns = {
      {MediaKind::pdf, std::regex(R"(\bpdfs?\b|\bdocuments?\b|\btoo_many_pdfs\b)", std::regex::icase)},
      {MediaKind::video, std::regex(R"(\bvideos?\b|\btoo_many_videos\b)", std::regex::icase)},
      {MediaKind::audio, std::regex(R"(\baudios?\b|\btoo_many_audios\b)", std::regex::icase)},
      {MediaKind::image, std::regex(R"(\bimages?\b|\btoo_many_images\b)", std::regex::icase)},
  };
  return patterns;
}

const std::vector<std::regex> &maxCountPatterns() {
  static const std::vector<std::regex> patterns = {
      std::regex(
          R"(\bmax(?:imum)?(?:\s+allowed)?(?:\s+(?:number\s+of\s+)?(?:images?|pdfs?|documents?|videos?|audios?))?(?:\s+for\s+model\s+\S+)?(?:\s+(?:of|is))?(?:\s*:\s*|\s*\(\s*|\s+)(\d+)\b)",
          std::regex::icase),
      std::regex(R"(\bat most (\d+) (?:new )?(?:image|pdf|document|video|audio)(?:s|\(s\))?\b)",
                 std::regex::icase),
      std::regex(R"(\b(?:\d+|images?|pdfs?|documents?|pages?|videos?|audios?)\s*>\s*(\d+)\b)",
                 std::regex::icase),
      std::regex(R"(\blimit\s*(?:of\s+|\(\s*)(\d+)\b)", std::regex::icase),
      std::regex(R"(\bmay include (one|\d+) (?:images?|pdfs?|documents?|videos?|audios?)\b)",
                 std::regex::icase),
  };
  return patterns;
}

const std::regex &scopedCapPattern() {
  static const std::regex pattern(R"(\bper (?:turn|message)\b)", std::regex::icase);
  return pattern;
}

Window toWindow(std::int64_t trigger) {
  return Window{trigger, trigger <= 1 ? trigger : std::max<std::int64_t>(1, (trigger * 3) / 4)};
}

std::optional<std::map<MediaKind, Window>> mergeCounts(
    const std::optional<std::map<MediaKind, Window>> &route,
    const std::optional<std::map<MediaKind, Window>> &session) {
  if (!route) return session;
  if (!session) return route;
  auto merged = *route;
  for (const MediaKind kind : KINDS) {
    const auto found = session->find(kind);
    if (found == session->end()) continue;
    const auto existing = merged.find(kind);
    if (existing == merged.end() || found->second.trigger < existing->second.trigger) merged[kind] = found->second;
  }
  return merged;
}

struct NextCap {
  bool reuse = false;
  bool explicitCap = false;
  std::int64_t cap = 0;
};

std::optional<NextCap> nextCap(std::int64_t count, const std::optional<int> &max, std::int64_t prev) {
  // Another concurrent session may have already lowered the route cap below
  // what this request sent.
  if (prev < count && (!max || static_cast<std::int64_t>(*max) >= prev)) return NextCap{true, false, 0};
  if (max && static_cast<std::int64_t>(*max) < count && static_cast<std::int64_t>(*max) < prev) {
    return NextCap{false, true, *max};
  }
  std::optional<std::int64_t> halved;
  if (count <= 1) {
    if (max && *max == 0 && prev > 0) halved = 0;
  } else {
    halved = std::max<std::int64_t>(1, std::min(count, prev) / 2);
  }
  if (!halved || *halved >= prev) return std::nullopt;
  return NextCap{false, false, *halved};
}

std::string routeKey(const Resolved &resolved) {
  std::string base;
  if (resolved.model.api.baseURL) {
    if (const auto *fixed = std::get_if<std::string>(&*resolved.model.api.baseURL)) base = *fixed;
  }
  return resolved.ref.providerID + "/" + resolved.ref.id + "/" + base;
}

}  // namespace

ParseResult parseMediaCountLimit(const std::string &message) {
  ParseResult result;
  for (const auto &[kind, pattern] : kindPatterns()) {
    if (std::regex_search(message, pattern)) result.kinds.push_back(kind);
  }
  if (result.kinds.empty()) {
    result.kinds.assign(KINDS.begin(), KINDS.end());
  }
  for (const auto &pattern : maxCountPatterns()) {
    std::smatch match;
    if (!std::regex_search(message, match, pattern)) continue;
    const std::string raw = match[1].str();
    if (raw == "one" || raw == "ONE") {
      result.max = 1;
    } else {
      result.max = std::stoi(raw);
    }
    break;
  }
  return result;
}

std::optional<Bounds> Service::bounds(const std::string &sessionID, const Resolved &resolved) const {
  const std::string key = routeKey(resolved);
  std::optional<std::map<MediaKind, Window>> route;
  if (const auto found = routeCounts_.find(key); found != routeCounts_.end()) route = found->second;
  std::optional<Bounds> session;
  if (const auto foundSession = sessions_.find(sessionID); foundSession != sessions_.end()) {
    if (const auto found = foundSession->second.find(key); found != foundSession->second.end()) session = found->second;
  }
  auto counts = mergeCounts(route, session ? session->counts : std::nullopt);
  if (!counts && (!session || !session->totalBytes)) return std::nullopt;
  Bounds out;
  out.counts = std::move(counts);
  if (session) out.totalBytes = session->totalBytes;
  return out;
}

bool Service::recordCountFailure(const std::string &sessionID, const Resolved &resolved, const std::string &message,
                                 const MediaCounts &sent) {
  const ParseResult parsed = parseMediaCountLimit(message);
  const std::string key = routeKey(resolved);
  std::optional<std::map<MediaKind, Window>> currentRoute;
  if (const auto found = routeCounts_.find(key); found != routeCounts_.end()) currentRoute = found->second;
  std::optional<std::map<MediaKind, Window>> currentSession;
  if (const auto foundSession = sessions_.find(sessionID); foundSession != sessions_.end()) {
    if (const auto found = foundSession->second.find(key); found != foundSession->second.end()) {
      currentSession = found->second.counts;
    }
  }
  const bool shareAcrossRoute = parsed.max.has_value() && !std::regex_search(message, scopedCapPattern());
  auto nextRoute = currentRoute;
  auto nextSession = currentSession;
  bool nextRouteChanged = false;
  bool nextSessionChanged = false;
  bool willShrink = false;
  constexpr std::int64_t INF = std::numeric_limits<std::int64_t>::max();

  for (const MediaKind kind : parsed.kinds) {
    if (sent[kind] == 0) continue;
    const std::int64_t routeTrigger =
        currentRoute && currentRoute->contains(kind) ? currentRoute->at(kind).trigger : INF;
    const std::int64_t sessionTrigger =
        currentSession && currentSession->contains(kind) ? currentSession->at(kind).trigger : INF;
    const std::int64_t prev = std::min(routeTrigger, sessionTrigger);
    const auto update = nextCap(sent[kind], parsed.max, prev);
    if (!update) continue;
    willShrink = true;
    if (update->reuse) continue;
    if (update->explicitCap && shareAcrossRoute) {
      if (!nextRoute) nextRoute.emplace();
      (*nextRoute)[kind] = toWindow(update->cap);
      nextRouteChanged = true;
    } else {
      if (!nextSession) nextSession.emplace();
      (*nextSession)[kind] = toWindow(update->cap);
      nextSessionChanged = true;
    }
  }

  if (!willShrink) return false;
  if (nextRouteChanged && nextRoute) routeCounts_[key] = *nextRoute;
  if (nextSessionChanged && nextSession) {
    auto &byRoute = sessions_[sessionID];
    Bounds &existing = byRoute[key];
    existing.counts = *nextSession;
  }
  return true;
}

bool Service::recordPayloadFailure(const std::string &sessionID, const Resolved &resolved, std::int64_t sentBytes) {
  if (sentBytes <= 0) return false;
  const std::string key = routeKey(resolved);
  std::optional<std::int64_t> previous;
  if (const auto session = sessions_.find(sessionID); session != sessions_.end()) {
    if (const auto found = session->second.find(key); found != session->second.end()) {
      if (found->second.totalBytes) previous = found->second.totalBytes->trigger;
    }
  }
  const std::int64_t trigger = !previous ? sentBytes - 1 : std::min(*previous - 1, sentBytes - 1);
  if (trigger < 0) return false;
  Bounds &target = sessions_[sessionID][key];
  target.totalBytes = Window{trigger, trigger / 2};
  return true;
}

void Service::clearSession(const std::string &sessionID) { sessions_.erase(sessionID); }

}  // namespace lazycode::ai::media_limit
