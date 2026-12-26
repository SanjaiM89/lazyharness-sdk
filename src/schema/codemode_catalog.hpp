#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::codemode_catalog {

using Json = lazycode::schema::Json;

struct Tool {
  std::string name;
  std::string description;
  // Read only for pinned tools, the only ones the catalog lists with a signature.
  std::string signature;
  bool pinned = false;
  // Registration order: OpenCode's own plugins register before others, so their tools come first.
  std::optional<double> order;

  bool operator==(const Tool &) const = default;
};

struct Entry;

struct Namespace {
  std::string name;
  std::optional<std::string> description;
  std::vector<Entry> tools;
};

struct Entry {
  std::string type;  // "tool" or "namespace"
  Tool tool;
  Namespace ns;

  Entry(Tool value) : type("tool"), tool(std::move(value)) {}
  Entry(Namespace value) : type("namespace"), ns(std::move(value)) {}
};

struct Inventory {
  std::vector<Entry> tools;
};

struct Block {
  // "tool", "namespace", "unlisted", "other" or "more".
  std::string tag;
  std::vector<std::string> path;
  std::string text;

  bool operator==(const Block &) const = default;
};

struct Catalog {
  std::string header;
  std::vector<Block> blocks;

  bool operator==(const Catalog &) const = default;
};

// The exact model-facing intro, ending with search's callable signature.
const std::string &header();

// Identifies a block across catalogs: an update replaces or retracts blocks by key.
std::string key(const Block &block);

// Builds the stored catalog from the current tool and namespace inventory.
Catalog build(const Inventory &inventory);

}  // namespace lazycode::schema::codemode_catalog

namespace lazycode::schema {

template <>
struct Codec<codemode_catalog::Block> {
  static codemode_catalog::Block decode(const Json &value);
  static Json encode(const codemode_catalog::Block &value);
};

template <>
struct Codec<codemode_catalog::Catalog> {
  static codemode_catalog::Catalog decode(const Json &value);
  static Json encode(const codemode_catalog::Catalog &value);
};

}  // namespace lazycode::schema
