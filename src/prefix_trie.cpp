#include "car/prefix_trie.hpp"

#include <functional>

namespace car {

PrefixTrie::PrefixTrie(std::chrono::milliseconds ttl)
    : root_(std::make_unique<Node>()), ttl_(ttl) {}

bool PrefixTrie::IsExpired(const Node& node) const {
  return std::chrono::steady_clock::now() - node.last_touched > ttl_;
}

void PrefixTrie::Insert(const std::vector<TokenId>& tokens,
                         ReplicaId replica_id) {
  std::unique_lock lock(mutex_);
  Node* cur = root_.get();
  const auto now = std::chrono::steady_clock::now();
  cur->last_touched = now;
  for (TokenId tok : tokens) {
    auto& child = cur->children[tok];
    if (!child) child = std::make_unique<Node>();
    cur = child.get();
    cur->last_touched = now;
    // Every node along the path is a valid prefix boundary a future
    // (possibly shorter) query might match against, not just the
    // final token — e.g. inserting prompt+completion must still let
    // a query for just the prompt find this replica.
    cur->replica_id = replica_id;
  }
}

std::optional<PrefixMatch> PrefixTrie::LongestPrefixMatch(
    const std::vector<TokenId>& tokens) const {
  std::shared_lock lock(mutex_);
  const Node* cur = root_.get();
  std::optional<PrefixMatch> best;

  for (std::size_t i = 0; i < tokens.size(); ++i) {
    auto it = cur->children.find(tokens[i]);
    if (it == cur->children.end() || IsExpired(*it->second)) break;
    cur = it->second.get();
    if (cur->replica_id.has_value()) {
      best = PrefixMatch{*cur->replica_id, i + 1};
    }
  }
  return best;
}

void PrefixTrie::EvictReplica(ReplicaId replica_id) {
  std::unique_lock lock(mutex_);
  // Full-tree walk: eviction is rare (replica failure/removal) compared
  // to lookups/inserts on the request hot path, so we trade a linear
  // scan here for a lock-cheap, allocation-free hot path above.
  std::vector<Node*> stack{root_.get()};
  while (!stack.empty()) {
    Node* node = stack.back();
    stack.pop_back();
    if (node->replica_id == replica_id) node->replica_id.reset();
    for (auto& [tok, child] : node->children) stack.push_back(child.get());
  }
}

std::size_t PrefixTrie::SweepExpired() {
  std::unique_lock lock(mutex_);
  std::size_t removed = 0;

  std::function<bool(Node&)> prune = [&](Node& node) -> bool {
    for (auto it = node.children.begin(); it != node.children.end();) {
      if (prune(*it->second)) {
        it = node.children.erase(it);
        ++removed;
      } else {
        ++it;
      }
    }
    // A node is prunable once it has no surviving children and its
    // own last-touched time is stale, regardless of whether it once
    // held a replica_id — an expired cache entry is exactly what we
    // want to drop.
    return node.children.empty() && IsExpired(node) && &node != root_.get();
  };
  prune(*root_);
  return removed;
}

std::size_t PrefixTrie::NodeCount() const {
  std::shared_lock lock(mutex_);
  std::size_t count = 0;
  std::vector<const Node*> stack{root_.get()};
  while (!stack.empty()) {
    const Node* node = stack.back();
    stack.pop_back();
    ++count;
    for (auto& [tok, child] : node->children) stack.push_back(child.get());
  }
  return count;
}

}  // namespace car
