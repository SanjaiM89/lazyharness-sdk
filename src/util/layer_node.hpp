#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <typeindex>
#include <utility>
#include <vector>

namespace lazycode::util::layer_node {

// A composition tag such as "global" or "location".
using Tag = std::string;

// A built set of services keyed by their C++ type.
class Context {
 public:
  template <class T>
  void set(std::shared_ptr<T> value) {
    services_[std::type_index(typeid(T))] = std::move(value);
  }

  template <class T>
  [[nodiscard]] std::shared_ptr<T> get() const {
    const auto found = services_.find(std::type_index(typeid(T)));
    if (found == services_.end()) return nullptr;
    return std::static_pointer_cast<T>(found->second);
  }

  [[nodiscard]] bool contains(std::type_index service) const;
  [[nodiscard]] std::shared_ptr<void> get(std::type_index service) const;
  void set(std::type_index service, std::shared_ptr<void> value);
  // Values from `other` win over values already here.
  void merge(const Context &other);
  [[nodiscard]] bool empty() const { return services_.empty(); }
  [[nodiscard]] const std::map<std::type_index, std::shared_ptr<void>> &services() const { return services_; }

 private:
  std::map<std::type_index, std::shared_ptr<void>> services_;
};

// A unit of service construction: building adds its outputs to a context that
// already holds its dependencies. Errors are exceptions. Copies share
// identity, so two nodes are the same implementation only when they were made
// from the same Layer value.
struct Layer {
  std::function<void(Context &)> build;
  std::shared_ptr<const int> identity = std::make_shared<const int>(0);
};

struct Definition;

// A graph value: a node, a group, or an unbound service declaration. Copies
// share identity through `definition`.
struct Graph {
  std::shared_ptr<Definition> definition;
  // Set for nodes made with a tag.
  std::optional<Tag> tag;
  // Set when the node was declared for a service.
  std::optional<std::type_index> service;
  bool isNode = false;

  [[nodiscard]] const std::string &name() const;
};

struct ProviderInput {
  // Exactly one of service or name identifies the node. A name beside a
  // service is only used in diagnostics.
  std::optional<std::type_index> service;
  std::optional<std::string> name;
  Layer layer;
  std::vector<Graph> deps;
};

// A provider node: a layer plus the nodes it depends on.
Graph make(const ProviderInput &input, std::optional<Tag> tag = std::nullopt);

// A service key with no implementation yet; the host or a replacement must
// provide it.
Graph unbound(std::type_index service, Tag tag);

// Ordered, associative composition: only the group's outputs are exposed.
Graph group(std::vector<Graph> dependencies);

struct Replacement {
  Graph source;
  Graph target;
};
using Replacements = std::vector<Replacement>;

// Replace a node, including every dependency on it, without acquiring its old
// wiring. A replacement node must carry the same tag.
Replacement replace(const Graph &source, const Graph &target);
Replacement replace(const Graph &source, Layer layer);

// Replace a single-service declaration with a partial mock.
Replacement mock(const Graph &source, Layer implementation);

// Decorate a provider's implementation while preserving its wiring.
Graph mapLayer(const Graph &provider, const std::function<Layer(const Layer &)> &transform);

struct Tags {
  std::map<std::string, Tag> values;
  std::map<std::string, std::vector<std::string>> config;

  // A provider node tagged with `name`; its dependencies may only carry
  // `name` or the tags `name` lists.
  Graph make(const std::string &name, const ProviderInput &input) const;
};

Tags tags(std::map<std::string, std::vector<std::string>> config);

// Every `tag` node `root` reaches, after replacements, including transitive
// `tag` dependencies.
std::vector<Graph> tagged(const Graph &root, const Tag &tag, const Replacements &replacements = {});

struct CompileOptions {
  Replacements replacements;
  // Share subgraphs rooted at this tag; give the remaining wiring a fresh map
  // for every build.
  std::optional<Tag> shared;
};

// A graph standing on a host: every `host.tag` node reads its service from
// `host.context` instead of being built, so children never acquire, retain or
// release the host's services.
struct Host {
  Tag tag;
  Context context;
  Replacements replacements;
};

struct ChildOptions {
  Host host;
  Replacements replacements;
};

// Resolve the final overrides before validating or acquiring anything.
Layer compile(const Graph &root, const CompileOptions &options = {});

// Compile a graph that stands on a host.
Layer compileChild(const Graph &root, const ChildOptions &options);

}  // namespace lazycode::util::layer_node
