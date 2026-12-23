#include "util/layer_node.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace lazycode::util::layer_node {

// The internal shape a Graph points at. Groups carry dependencies only,
// unbound declarations a service key, and provider nodes a layer.
struct Definition {
  enum class Kind { group, unbound, layer };

  Kind kind = Kind::group;
  std::string name;
  Layer implementation;
  std::vector<Graph> dependencies;
  std::optional<std::type_index> service;
};

namespace {

std::string serviceName(std::type_index service) { return std::string(service.name()); }

}  // namespace

const std::string &Graph::name() const {
  static const std::string empty;
  return definition ? definition->name : empty;
}

bool Context::contains(std::type_index service) const { return services_.find(service) != services_.end(); }

std::shared_ptr<void> Context::get(std::type_index service) const {
  const auto found = services_.find(service);
  return found == services_.end() ? nullptr : found->second;
}

void Context::set(std::type_index service, std::shared_ptr<void> value) {
  services_[service] = std::move(value);
}

void Context::merge(const Context &other) {
  for (const auto &[service, value] : other.services_) services_[service] = value;
}

namespace {

std::string displayName(const ProviderInput &input) {
  if (input.name) return *input.name;
  if (input.service) return serviceName(*input.service);
  return "node";
}

}  // namespace

Graph make(const ProviderInput &input, std::optional<Tag> tag) {
  if (!input.layer.build) throw std::invalid_argument("A layer node requires an Effect Layer");
  if (!input.service && !input.name) throw std::invalid_argument("A layer node requires a service or a name");
  auto definition = std::make_shared<Definition>();
  definition->kind = Definition::Kind::layer;
  definition->name = displayName(input);
  definition->implementation = input.layer;
  definition->dependencies = input.deps;
  definition->service = input.service;
  return Graph{definition, tag, input.service, true};
}

Graph unbound(std::type_index service, Tag tag) {
  auto definition = std::make_shared<Definition>();
  definition->kind = Definition::Kind::unbound;
  definition->name = serviceName(service);
  definition->service = service;
  return Graph{definition, std::move(tag), service, true};
}

Graph group(std::vector<Graph> dependencies) {
  auto definition = std::make_shared<Definition>();
  definition->kind = Definition::Kind::group;
  definition->name = "group";
  definition->dependencies = std::move(dependencies);
  return Graph{definition, std::nullopt, std::nullopt, false};
}

Replacement replace(const Graph &source, const Graph &target) {
  if (!source.isNode) throw std::invalid_argument("A replacement source must be a node");
  if (!target.isNode) throw std::invalid_argument("A replacement must be a node or an Effect Layer");
  if (target.tag != source.tag) throw std::invalid_argument("Cannot replace " + source.name() + " across tags");
  return Replacement{source, target};
}

Replacement replace(const Graph &source, Layer layer) {
  if (!source.isNode) throw std::invalid_argument("A replacement source must be a node");
  ProviderInput input;
  input.name = source.name();
  input.layer = std::move(layer);
  return Replacement{source, make(input, source.tag)};
}

Replacement mock(const Graph &source, Layer implementation) {
  if (!source.service) throw std::invalid_argument("Cannot mock layer node without a service: " + source.name());
  ProviderInput input;
  input.service = source.service;
  input.layer = std::move(implementation);
  return Replacement{source, make(input, source.tag)};
}

Graph mapLayer(const Graph &provider, const std::function<Layer(const Layer &)> &transform) {
  if (!provider.isNode || !provider.definition || provider.definition->kind != Definition::Kind::layer) {
    throw std::invalid_argument("Cannot map unbound layer node: " + provider.name());
  }
  auto definition = std::make_shared<Definition>(*provider.definition);
  definition->implementation = transform(definition->implementation);
  return Graph{definition, provider.tag, provider.service, true};
}

Tags tags(std::map<std::string, std::vector<std::string>> config) {
  Tags out;
  out.config = std::move(config);
  for (const auto &[name, allowed] : out.config) {
    (void)allowed;
    out.values[name] = name;
  }
  return out;
}

Graph Tags::make(const std::string &name, const ProviderInput &input) const {
  const auto found = values.find(name);
  if (found == values.end()) throw std::invalid_argument("Unknown tag: " + name);
  for (const auto &dependency : input.deps) {
    if (!dependency.tag || *dependency.tag == name) continue;
    const auto allowed = config.find(name);
    const auto &tagsAllowed = allowed == config.end() ? std::vector<std::string>{} : allowed->second;
    if (std::find(tagsAllowed.begin(), tagsAllowed.end(), *dependency.tag) == tagsAllowed.end()) {
      throw std::invalid_argument("Invalid tag dependencies: " + *dependency.tag);
    }
  }
  return lazycode::util::layer_node::make(input, found->second);
}

namespace {

// A node after resolution: the layer to run plus its resolved dependencies.
struct Resolved {
  std::string name;
  Layer implementation;
  std::vector<std::shared_ptr<Resolved>> dependencies;
  bool shared = false;
  bool borrowed = false;
  std::optional<std::type_index> service;
  std::shared_ptr<void> borrowedValue;
};

using ResolvedList = std::vector<std::shared_ptr<Resolved>>;

struct Domain {
  bool shared = false;
  // Resolved nodes by graph identity.
  std::map<const Definition *, ResolvedList> cache;
  // Deduplicated nodes by implementation identity.
  std::map<const int *, std::shared_ptr<Resolved>> definitions;
};

struct Resolution {
  std::map<const Definition *, Graph> targets;
  std::optional<Tag> shared;
  std::optional<Host> host;
  std::vector<const Definition *> stack;
  Domain sharedDomain{true};
  Domain localDomain{false};
};

void append(ResolvedList &into, const ResolvedList &items) { into.insert(into.end(), items.begin(), items.end()); }

bool sameDependencies(const Resolved &node, const ResolvedList &dependencies) {
  if (node.dependencies.size() != dependencies.size()) return false;
  for (size_t index = 0; index < dependencies.size(); ++index) {
    if (node.dependencies[index] != dependencies[index]) return false;
  }
  return true;
}

std::shared_ptr<Resolved> borrow(const Graph &node, const Context &context) {
  auto resolved = std::make_shared<Resolved>();
  resolved->name = node.name();
  resolved->borrowed = true;
  resolved->service = node.service;
  if (node.service) {
    resolved->borrowedValue = context.get(*node.service);
    if (!resolved->borrowedValue) {
      throw std::runtime_error("Host context is missing " + node.name() + "; build it on the host before its children");
    }
  }
  return resolved;
}

ResolvedList resolve(Resolution &state, const Graph &graph, Domain &domain);

ResolvedList resolveDefinition(Resolution &state, const Graph &graph, Domain &domain) {
  // Host nodes keep their tag through any replacement, so the host's choice
  // is already in its context.
  if (state.host && graph.isNode && graph.tag == state.host->tag) return {borrow(graph, state.host->context)};

  const auto target = state.targets.find(graph.definition.get());
  if (target != state.targets.end() && target->second.definition != graph.definition) {
    return resolve(state, target->second, domain);
  }

  const Definition &definition = *graph.definition;
  if (definition.kind == Definition::Kind::group) {
    ResolvedList out;
    for (const auto &dependency : definition.dependencies) append(out, resolve(state, dependency, domain));
    return out;
  }
  if (definition.kind == Definition::Kind::unbound) {
    throw std::runtime_error("Unbound layer node: " + definition.name);
  }

  ResolvedList dependencies;
  for (const auto &dependency : definition.dependencies) append(dependencies, resolve(state, dependency, domain));

  const auto existing = domain.definitions.find(definition.implementation.identity.get());
  if (existing == domain.definitions.end()) {
    auto node = std::make_shared<Resolved>();
    node->name = definition.name;
    node->implementation = definition.implementation;
    node->dependencies = dependencies;
    node->shared = domain.shared;
    node->service = graph.service;
    domain.definitions[definition.implementation.identity.get()] = node;
    return {node};
  }
  if (!sameDependencies(*existing->second, dependencies)) {
    throw std::runtime_error("Layer " + definition.name +
                             " is wired to different dependencies; use a distinct implementation Layer");
  }
  return {existing->second};
}

ResolvedList resolve(Resolution &state, const Graph &graph, Domain &domain) {
  if (!graph.definition) throw std::invalid_argument("Cannot compile an empty graph");
  Domain &current = domain.shared || (state.shared && graph.isNode && graph.tag == *state.shared) ? state.sharedDomain
                                                                                                : state.localDomain;
  const auto cached = current.cache.find(graph.definition.get());
  if (cached != current.cache.end()) return cached->second;

  const auto cycle = std::find(state.stack.begin(), state.stack.end(), graph.definition.get());
  if (cycle != state.stack.end()) {
    std::string chain;
    for (auto item = cycle; item != state.stack.end(); ++item) chain += (*item)->name + " -> ";
    chain += graph.name();
    throw std::runtime_error("Cycle detected in layer graph: " + chain);
  }

  state.stack.push_back(graph.definition.get());
  ResolvedList result = resolveDefinition(state, graph, current);
  state.stack.pop_back();
  current.cache[graph.definition.get()] = result;
  return result;
}

using Memo = std::map<const Resolved *, Context>;

// Builds one node and returns only the services it adds, so a shared memo
// entry never carries one build's ambient services into another.
Context buildNode(Memo &sharedMemo, Memo &localMemo, const std::shared_ptr<Resolved> &node, const Context &ambient) {
  Memo &memo = node->shared ? sharedMemo : localMemo;
  const auto cached = memo.find(node.get());
  if (cached != memo.end()) return cached->second;

  if (node->borrowed) {
    Context out;
    if (node->service && node->borrowedValue) out.set(*node->service, node->borrowedValue);
    return memo[node.get()] = std::move(out);
  }

  Context dependencies = ambient;
  for (const auto &dependency : node->dependencies) dependencies.merge(buildNode(sharedMemo, localMemo, dependency, dependencies));

  Context built = dependencies;
  node->implementation.build(built);

  Context outputs;
  for (const auto &[service, value] : built.services()) {
    if (!dependencies.contains(service) || dependencies.get(service) != value) outputs.set(service, value);
  }
  return memo[node.get()] = std::move(outputs);
}

Layer compileGraph(const Graph &root, Replacements replacements, std::optional<Tag> shared, std::optional<Host> host) {
  Resolution state;
  state.shared = std::move(shared);
  state.host = std::move(host);
  for (const auto &item : replacements) state.targets[item.source.definition.get()] = item.target;
  const ResolvedList roots = resolve(state, root, state.localDomain);

  auto sharedMemo = std::make_shared<Memo>();
  Layer layer;
  layer.build = [roots, shared = state.shared, hosted = state.host.has_value(), sharedMemo](Context &ambient) {
    Memo fresh;
    Memo &local = !shared && !hosted ? *sharedMemo : fresh;
    Context context = ambient;
    for (const auto &root : roots) context.merge(buildNode(*sharedMemo, local, root, context));
    ambient.merge(context);
  };
  return layer;
}

}  // namespace

std::vector<Graph> tagged(const Graph &root, const Tag &tag, const Replacements &replacements) {
  std::map<const Definition *, Graph> targets;
  for (const auto &item : replacements) targets[item.source.definition.get()] = item.target;

  std::map<const Definition *, bool> seen;
  std::vector<Graph> found;
  std::vector<Graph> pending{root};
  while (!pending.empty()) {
    const Graph graph = pending.back();
    pending.pop_back();
    if (!graph.definition || seen[graph.definition.get()]) continue;
    seen[graph.definition.get()] = true;
    const auto target = targets.find(graph.definition.get());
    if (target != targets.end() && target->second.definition != graph.definition) {
      pending.push_back(target->second);
      continue;
    }
    if (graph.isNode && graph.tag == tag) found.push_back(graph);
    if (graph.definition->kind == Definition::Kind::unbound) continue;
    for (const auto &dependency : graph.definition->dependencies) pending.push_back(dependency);
  }
  return found;
}

Layer compile(const Graph &root, const CompileOptions &options) {
  return compileGraph(root, options.replacements, options.shared, std::nullopt);
}

Layer compileChild(const Graph &root, const ChildOptions &options) {
  for (const auto &item : options.replacements) {
    if (item.source.isNode && item.source.tag == options.host.tag) {
      throw std::runtime_error("Cannot replace " + item.source.name() + " in a child graph: its host builds " +
                               options.host.tag + " nodes");
    }
  }
  Replacements merged = options.host.replacements;
  merged.insert(merged.end(), options.replacements.begin(), options.replacements.end());
  return compileGraph(root, std::move(merged), std::nullopt, options.host);
}

}  // namespace lazycode::util::layer_node
