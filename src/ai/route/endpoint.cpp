#include "ai/route/endpoint.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace lazycode::ai::route::endpoint {

namespace {

std::string encodeComponent(std::string_view value) {
  // application/x-www-form-urlencoded, as URLSearchParams serializes.
  std::string out;
  for (const char c : value) {
    const auto byte = static_cast<unsigned char>(c);
    if (std::isalnum(byte) != 0 || c == '*' || c == '-' || c == '.' || c == '_') {
      out += c;
    } else if (c == ' ') {
      out += '+';
    } else {
      char buffer[4];
      std::snprintf(buffer, sizeof(buffer), "%%%02X", byte);
      out += buffer;
    }
  }
  return out;
}

std::string decodeComponent(std::string_view value) {
  std::string out;
  for (size_t index = 0; index < value.size(); ++index) {
    if (value[index] == '+') {
      out += ' ';
    } else if (value[index] == '%' && index + 2 < value.size()) {
      const std::string hex(value.substr(index + 1, 2));
      try {
        out += static_cast<char>(std::stoi(hex, nullptr, 16));
        index += 2;
      } catch (...) {
        out += value[index];
      }
    } else {
      out += value[index];
    }
  }
  return out;
}

}  // namespace

std::optional<URL> URL::parse(std::string_view value) {
  const size_t schemeEnd = value.find("://");
  if (schemeEnd == std::string_view::npos || schemeEnd == 0) return std::nullopt;
  if (std::isalpha(static_cast<unsigned char>(value[0])) == 0) return std::nullopt;
  for (size_t index = 1; index < schemeEnd; ++index) {
    const char c = value[index];
    if (std::isalnum(static_cast<unsigned char>(c)) == 0 && c != '+' && c != '-' && c != '.') return std::nullopt;
  }

  URL out;
  out.scheme_ = std::string(value.substr(0, schemeEnd));
  const size_t authorityStart = schemeEnd + 3;
  const size_t authorityEnd = value.find_first_of("/?#", authorityStart);
  out.authority_ =
      std::string(value.substr(authorityStart, authorityEnd == std::string_view::npos ? std::string_view::npos
                                                                                      : authorityEnd - authorityStart));
  if (out.authority_.empty()) return std::nullopt;

  const size_t pathStart = authorityEnd;
  const size_t queryStart = pathStart == std::string_view::npos ? std::string_view::npos : value.find('?', pathStart);
  const size_t fragmentStart =
      pathStart == std::string_view::npos ? std::string_view::npos : value.find('#', pathStart);
  size_t pathEnd = value.size();
  if (queryStart != std::string_view::npos) pathEnd = std::min(pathEnd, queryStart);
  if (fragmentStart != std::string_view::npos) pathEnd = std::min(pathEnd, fragmentStart);
  out.path_ = pathStart == std::string_view::npos ? std::string() : std::string(value.substr(pathStart, pathEnd - pathStart));
  if (out.path_.empty()) out.path_ = "/";

  if (queryStart != std::string_view::npos) {
    size_t queryEnd = fragmentStart == std::string_view::npos ? value.size() : fragmentStart;
    const std::string query(value.substr(queryStart + 1, queryEnd - queryStart - 1));
    size_t start = 0;
    while (start <= query.size()) {
      const size_t amp = query.find('&', start);
      const std::string pair = query.substr(start, amp == std::string::npos ? std::string::npos : amp - start);
      if (!pair.empty()) {
        const size_t equals = pair.find('=');
        out.query_.emplace_back(decodeComponent(pair.substr(0, equals)),
                                equals == std::string::npos ? std::string() : decodeComponent(pair.substr(equals + 1)));
      }
      if (amp == std::string::npos) break;
      start = amp + 1;
    }
  }
  return out;
}

void URL::setSearchParam(const std::string &key, const std::string &value) {
  bool replaced = false;
  for (auto item = query_.begin(); item != query_.end();) {
    if (item->first != key) {
      ++item;
      continue;
    }
    if (!replaced) {
      item->second = value;
      replaced = true;
      ++item;
    } else {
      item = query_.erase(item);
    }
  }
  if (!replaced) query_.emplace_back(key, value);
}

void URL::deleteSearchParam(const std::string &key) {
  query_.erase(std::remove_if(query_.begin(), query_.end(), [&](const auto &item) { return item.first == key; }),
               query_.end());
}

void URL::appendSearchParam(const std::string &key, const std::string &value) {
  query_.emplace_back(key, value);
}

std::string URL::toString() const {
  std::string out = scheme_ + "://" + authority_ + path_;
  if (!query_.empty()) {
    out += '?';
    for (size_t index = 0; index < query_.size(); ++index) {
      if (index > 0) out += '&';
      out += encodeComponent(query_[index].first) + "=" + encodeComponent(query_[index].second);
    }
  }
  return out;
}

std::string trimBaseUrl(std::string value) {
  while (!value.empty() && value.back() == '/') value.pop_back();
  return value;
}

}  // namespace lazycode::ai::route::endpoint
