#include "ai/cost.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <functional>
#include <limits>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace lazycode::ai::cost {

namespace {

// Price records are handled dynamically like upstream's object spreads, and
// key order matters (the first cache-write lifetime, the first factor value),
// so objects keep insertion order here.
using Ordered = nlohmann::ordered_json;

Ordered fromJson(const lazycode::schema::Json &value) { return Ordered::parse(value.dump()); }

const Ordered *member(const Ordered &object, const std::string &key) {
  if (!object.is_object()) return nullptr;
  const auto found = object.find(key);
  return found == object.end() ? nullptr : &*found;
}

std::optional<double> numberAt(const Ordered &object, const std::string &key) {
  const Ordered *value = member(object, key);
  if (value == nullptr || !value->is_number()) return std::nullopt;
  return value->get<double>();
}

double numberOr(const Ordered *value, double fallback) {
  return value != nullptr && value->is_number() ? value->get<double>() : fallback;
}

Ordered cacheToJson(const schema::CachePrices &cache) {
  Ordered out = Ordered::object();
  if (cache.read) out["read"] = *cache.read;
  if (cache.write) {
    std::visit(
        [&out](const auto &write) {
          using T = std::decay_t<decltype(write)>;
          if constexpr (std::is_same_v<T, double>) {
            out["write"] = write;
          } else {
            Ordered byLifetime = Ordered::object();
            for (const auto &[ttl, price] : write) byLifetime[ttl] = price;
            out["write"] = byLifetime;
          }
        },
        *cache.write);
  }
  if (cache.storage) out["storage"] = *cache.storage;
  return out;
}

Ordered inputPricesToJson(const schema::InputPrices &prices) {
  Ordered out = Ordered::object();
  out["price"] = prices.price;
  Ordered cache = Ordered::object();
  if (prices.cache) cache = cacheToJson(*prices.cache);
  if (prices.explicit_) cache["explicit"] = cacheToJson(*prices.explicit_);
  if (!cache.empty()) out["cache"] = std::move(cache);
  if (prices.unit) out["unit"] = *prices.unit;
  if (prices.overrides) out["overrides"] = fromJson(*prices.overrides);
  return out;
}

Ordered outputPricesToJson(const schema::OutputPrices &prices) {
  Ordered out = Ordered::object();
  out["price"] = prices.price;
  if (prices.reasoning) out["reasoning"] = *prices.reasoning;
  if (prices.unit) out["unit"] = *prices.unit;
  if (prices.overrides) out["overrides"] = fromJson(*prices.overrides);
  return out;
}

Ordered modalityToJson(const schema::ModalityCost &modality) {
  Ordered out = Ordered::object();
  if (modality.input) out["input"] = inputPricesToJson(*modality.input);
  if (modality.output) out["output"] = outputPricesToJson(*modality.output);
  return out;
}

Ordered costToJson(const schema::Cost &cost) {
  Ordered out = Ordered::object();
  if (cost.text) out["text"] = modalityToJson(*cost.text);
  if (cost.image) out["image"] = modalityToJson(*cost.image);
  if (cost.audio) out["audio"] = modalityToJson(*cost.audio);
  if (cost.video) out["video"] = modalityToJson(*cost.video);
  if (cost.webSearch) out["webSearch"] = fromJson(*cost.webSearch);
  if (cost.multipliers) out["multipliers"] = fromJson(*cost.multipliers);
  return out;
}

bool factEquals(const Fact &fact, const Ordered &value) {
  if (const auto *text = std::get_if<std::string>(&fact))
    return value.is_string() && value.get<std::string>() == *text;
  if (const auto *number = std::get_if<double>(&fact))
    return value.is_number() && value.get<double>() == *number;
  if (const auto *flag = std::get_if<bool>(&fact)) return value.is_boolean() && value.get<bool>() == *flag;
  return false;
}

// Strings compare lexicographically, so ISO dates and "HH:MM" times work.
// Mixed types never match.
double order(const Fact &fact, const Ordered &value) {
  if (const auto *number = std::get_if<double>(&fact); number != nullptr && value.is_number())
    return *number - value.get<double>();
  if (const auto *text = std::get_if<std::string>(&fact); text != nullptr && value.is_string()) {
    const std::string &other = value.get_ref<const std::string &>();
    return *text < other ? -1 : *text > other ? 1 : 0;
  }
  return std::numeric_limits<double>::quiet_NaN();
}

bool holds(const Ordered &condition, const Fact &fact) {
  if (const Ordered *equals = member(condition, "equals")) return factEquals(fact, *equals);
  if (const Ordered *in = member(condition, "in"); in != nullptr && in->is_array()) {
    for (const auto &item : *in) {
      if (factEquals(fact, item)) return true;
    }
    return false;
  }
  if (const Ordered *gt = member(condition, "gt")) return order(fact, *gt) > 0;
  if (const Ordered *gte = member(condition, "gte")) return order(fact, *gte) >= 0;
  if (const Ordered *lt = member(condition, "lt")) return order(fact, *lt) < 0;
  if (const Ordered *lte = member(condition, "lte")) return order(fact, *lte) <= 0;
  return false;
}

// True or false when every key it names has a fact; nullopt otherwise, which
// skips the rule.
std::optional<bool> matches(const Ordered &when, const Facts &facts) {
  std::vector<std::optional<bool>> results;
  if (const Ordered *all = member(when, "all"); all != nullptr && all->is_array()) {
    for (const auto &item : *all) results.push_back(matches(item, facts));
  }
  if (const Ordered *any = member(when, "any"); any != nullptr && any->is_array()) {
    std::vector<std::optional<bool>> anyOf;
    for (const auto &item : *any) anyOf.push_back(matches(item, facts));
    if (std::find(anyOf.begin(), anyOf.end(), std::nullopt) != anyOf.end()) {
      results.push_back(std::nullopt);
    } else {
      results.push_back(std::find(anyOf.begin(), anyOf.end(), std::optional<bool>(true)) != anyOf.end());
    }
  }
  if (const Ordered *not_ = member(when, "not")) {
    const auto notOf = matches(*not_, facts);
    results.push_back(notOf.has_value() ? std::optional<bool>(!*notOf) : std::nullopt);
  }
  for (const auto &[key, condition] : when.items()) {
    if (key == "all" || key == "any" || key == "not") continue;
    const auto fact = facts.find(key);
    results.push_back(fact == facts.end() ? std::nullopt : std::optional<bool>(holds(condition, fact->second)));
  }
  if (std::find(results.begin(), results.end(), std::nullopt) != results.end()) return std::nullopt;
  return std::all_of(results.begin(), results.end(), [](const std::optional<bool> &value) { return *value; });
}

// Matching overrides merge field by field, nested objects included, in order.
Ordered merge(const Ordered &base, const Ordered &patch) {
  std::vector<std::string> keys;
  for (const auto &[key, unused] : base.items()) {
    (void)unused;
    keys.push_back(key);
  }
  for (const auto &[key, unused] : patch.items()) {
    (void)unused;
    if (!base.contains(key)) keys.push_back(key);
  }
  Ordered out = Ordered::object();
  for (const auto &key : keys) {
    const Ordered *before = member(base, key);
    const Ordered *after = member(patch, key);
    if (key == "when" || after == nullptr) {
      if (before != nullptr) out[key] = *before;
      continue;
    }
    out[key] = before != nullptr && before->is_object() && after->is_object() ? merge(*before, *after) : *after;
  }
  return out;
}

Ordered overridePrices(const Ordered &prices, const Facts &facts) {
  Ordered merged = prices;
  const Ordered *overrides = member(prices, "overrides");
  if (overrides == nullptr || !overrides->is_array()) return merged;
  for (const auto &item : *overrides) {
    const Ordered *when = member(item, "when");
    if (when == nullptr) continue;
    if (matches(*when, facts) != std::optional<bool>(true)) continue;
    merged = merge(merged, item);
  }
  return merged;
}

double factorAt(const Ordered &factor, const std::vector<std::string> &path) {
  const Ordered *node = &factor;
  for (const auto &key : path) {
    if (node == nullptr) break;
    if (node->is_number()) break;
    if (!node->is_object()) {
      node = nullptr;
      break;
    }
    const auto found = node->find(key);
    node = found == node->end() ? nullptr : &*found;
  }
  if (node == nullptr) return 1;
  if (node->is_number()) return node->get<double>();
  if (node->is_object()) {
    for (const auto &[key, value] : node->items()) {
      (void)key;
      return value.is_number() ? value.get<double>() : 1;
    }
  }
  return 1;
}

double quantityOf(const Ordered &usage, const std::string &modality, const std::string &side,
                  const std::string &unit) {
  if (modality == "text") {
    if (unit != "character" || side != "input") return 0;
    const Ordered *experimental = member(usage, "experimental");
    return experimental == nullptr ? 0 : numberOr(member(*experimental, "inputCharacters"), 0);
  }
  const Ordered *modalityUse = member(usage, modality);
  const Ordered *meter = modalityUse == nullptr ? nullptr : member(*modalityUse, side);
  if (unit == "token") return meter == nullptr ? 0 : numberOr(member(*meter, "tokens"), 0);
  if (unit == "image") return meter == nullptr ? 0 : numberOr(member(*meter, "images"), 0);
  if (unit == "megapixel") return meter == nullptr ? 0 : numberOr(member(*meter, "megapixels"), 0);
  const double seconds = meter == nullptr ? 0 : numberOr(member(*meter, "seconds"), 0);
  if (unit == "second") return seconds;
  if (unit == "minute") return seconds / 60;
  return 0;
}

struct Priced {
  std::string side;
  std::string unit;
  double quantity = 0;
  double usd = 0;
};

std::string unitOf(const Ordered &source) {
  const Ordered *unit = member(source, "unit");
  return unit != nullptr && unit->is_string() ? unit->get<std::string>() : std::string("token");
}

Priced price(const Ordered &cost, const Ordered &usage, const Facts &facts,
             const std::function<double(const std::vector<std::string> &)> &factor, const std::string &modality,
             const std::string &side, double pricedElsewhere = 0) {
  const Ordered *modalityCost = member(cost, modality);
  const Ordered *source = modalityCost == nullptr ? nullptr : member(*modalityCost, side);
  if (source == nullptr) return Priced{side, "token", 0, 0};
  const std::string unit = unitOf(*source);
  const Ordered prices = overridePrices(*source, facts);
  const double perUnit = unit == "token" || unit == "character" ? 1'000'000.0 : 1.0;
  const auto at = [&](double amount, std::optional<double> value, std::vector<std::string> path) {
    std::vector<std::string> full = {modality, side};
    full.insert(full.end(), path.begin(), path.end());
    return amount * value.value_or(0) * factor(full) / perUnit;
  };

  if (modality != "text" || unit != "token") {
    const double quantity = quantityOf(usage, modality, side, unit);
    return Priced{side, unit, quantity, at(quantity, numberAt(prices, "price"), {"price"})};
  }

  if (side == "output") {
    const double reasoning = numberOr(member(usage, "reasoningTokens"), 0);
    const double visible = std::max(0.0, numberOr(member(usage, "outputTokens"), 0) - reasoning - pricedElsewhere);
    const std::optional<double> reasoningPrice =
        prices.contains("reasoning") ? numberAt(prices, "reasoning") : std::nullopt;
    const double usd =
        at(visible, numberAt(prices, "price"), {"price"}) +
        at(reasoning, reasoningPrice.has_value() ? reasoningPrice : numberAt(prices, "price"),
           reasoningPrice.has_value() ? std::vector<std::string>{"reasoning"} : std::vector<std::string>{"price"});
    return Priced{side, unit, visible + reasoning, usd};
  }

  const Ordered *cache = member(prices, "cache");
  const double read = numberOr(member(usage, "cacheReadInputTokens"), 0);
  const double write = numberOr(member(usage, "cacheWriteInputTokens"), 0);
  const double nonCached = numberOr(member(usage, "nonCachedInputTokens"),
                                    numberOr(member(usage, "inputTokens"), 0) - read - write);
  const double fresh = std::max(0.0, nonCached - pricedElsewhere);

  const Ordered *writePrice = nullptr;
  if (cache != nullptr) {
    writePrice = member(*cache, "write");
    if (writePrice == nullptr) {
      if (const Ordered *explicit_ = member(*cache, "explicit")) writePrice = member(*explicit_, "write");
    }
  }
  std::optional<std::string> ttl;
  if (const auto found = facts.find("cacheTTL"); found != facts.end()) {
    if (const auto *text = std::get_if<std::string>(&found->second)) ttl = *text;
  }
  const bool matchedTTL =
      writePrice != nullptr && writePrice->is_object() && ttl.has_value() && writePrice->contains(*ttl);

  std::optional<double> chosenWrite;
  std::vector<std::string> writePath = {"cache", "write"};
  if (writePrice == nullptr) {
    chosenWrite = numberAt(prices, "price");
  } else if (writePrice->is_object()) {
    if (matchedTTL) {
      const auto &value = (*writePrice)[*ttl];
      if (value.is_number()) chosenWrite = value.get<double>();
      writePath.push_back(*ttl);
    } else if (!writePrice->empty()) {
      const auto &value = *writePrice->begin();
      if (value.is_number()) chosenWrite = value.get<double>();
    }
  } else if (writePrice->is_number()) {
    chosenWrite = writePrice->get<double>();
  }

  std::optional<double> cacheRead;
  if (cache != nullptr) {
    cacheRead = numberAt(*cache, "read");
    if (!cacheRead.has_value()) {
      if (const Ordered *explicit_ = member(*cache, "explicit")) cacheRead = numberAt(*explicit_, "read");
    }
  }
  if (!cacheRead.has_value()) cacheRead = numberAt(prices, "price");

  const double usd = at(fresh, numberAt(prices, "price"), {"price"}) + at(read, cacheRead, {"cache", "read"}) +
                     at(write, chosenWrite, writePath);
  return Priced{side, unit, fresh + read + write, usd};
}

}  // namespace

double estimateCost(const schema::Cost &cost, const schema::Usage &usage, const Facts &facts) {
  const Ordered prices = costToJson(cost);
  const Ordered usageJson = fromJson(lazycode::schema::encode(usage));

  std::vector<Ordered> multipliers;
  if (const Ordered *list = member(prices, "multipliers"); list != nullptr && list->is_array()) {
    for (const auto &rule : *list) {
      const Ordered *when = member(rule, "when");
      if (when != nullptr && matches(*when, facts) == std::optional<bool>(true)) multipliers.push_back(rule);
    }
  }
  const auto factor = [&multipliers](const std::vector<std::string> &path) {
    double product = 1;
    for (const auto &rule : multipliers) {
      if (const Ordered *value = member(rule, "factor")) product *= factorAt(*value, path);
    }
    return product;
  };

  std::vector<Priced> media;
  for (const std::string modality : {"image", "audio", "video"}) {
    for (const std::string side : {"input", "output"}) {
      media.push_back(price(prices, usageJson, facts, factor, modality, side));
    }
  }
  // Tokens a modality prices on its own leave the text count.
  const auto tokens = [&media](const std::string &side) {
    double sum = 0;
    for (const auto &item : media) {
      if (item.side == side && item.unit == "token") sum += item.quantity;
    }
    return sum;
  };
  std::vector<Priced> text;
  for (const std::string side : {"input", "output"}) {
    text.push_back(price(prices, usageJson, facts, factor, "text", side, tokens(side)));
  }

  double total = 0;
  for (const auto &item : text) total += item.usd;
  for (const auto &item : media) total += item.usd;

  std::optional<Ordered> search;
  if (const Ordered *web = member(prices, "webSearch")) search = overridePrices(*web, facts);
  const double searchPrice = search.has_value() ? numberAt(*search, "price").value_or(0) : 0;
  total += numberOr(member(usageJson, "webSearches"), 0) * searchPrice * factor({"webSearch", "price"}) / 1000;
  return total;
}

Facts costFacts(const schema::Usage &usage, const lazycode::schema::Json &body,
                std::chrono::system_clock::time_point now, const std::optional<std::string> &cacheTTL) {
  Facts facts;
  if (body.is_object()) {
    if (const auto tier = body.find("service_tier"); tier != body.end() && tier->is_string()) {
      facts["serviceTier"] = tier->get<std::string>();
    } else if (const auto speed = body.find("speed"); speed != body.end() && *speed == "fast") {
      facts["serviceTier"] = std::string("fast");
    }
  }
  const std::optional<double> context = usage.contextTokens.has_value() ? usage.contextTokens : usage.inputTokens;
  if (context.has_value()) facts["context"] = *context;
  if (cacheTTL.has_value()) facts["cacheTTL"] = *cacheTTL;
  facts["batch"] = false;

  const std::time_t time = std::chrono::system_clock::to_time_t(now);
  std::tm fields{};
  gmtime_r(&time, &fields);
  char date[16];
  std::strftime(date, sizeof date, "%Y-%m-%d", &fields);
  facts["date"] = std::string(date);
  static const char *days[] = {"sun", "mon", "tue", "wed", "thu", "fri", "sat"};
  facts["utcDays"] = std::string(days[fields.tm_wday]);
  char hours[8];
  std::strftime(hours, sizeof hours, "%H:%M", &fields);
  facts["utcHours"] = std::string(hours);
  return facts;
}

}  // namespace lazycode::ai::cost
