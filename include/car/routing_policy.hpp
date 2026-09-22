#pragma once

#include <atomic>
#include <vector>

#include "car/prefix_trie.hpp"
#include "car/replica_pool.hpp"

namespace car {

enum class RouteReason { kPrefixHit, kLeastLoadedFallback, kRoundRobinBaseline };

struct RouteDecision {
  ReplicaId replica_id{};
  RouteReason reason{};
  std::size_t matched_tokens{0};
};

// Minimum matched-token count before a prefix hit is trusted over
// least-loaded fallback. Short matches (e.g. shared system-prompt
// boilerplate) aren't worth pinning a request to a busier replica.
inline constexpr std::size_t kMinPrefixMatchTokens = 16;

// Decides which replica should serve a given prompt: longest-prefix
// match against the shadow trie when the match is long enough to be
// worth the affinity, otherwise the least-loaded healthy replica.
//
// Also supports a round-robin-only baseline mode (ignores the trie
// entirely) so the router can be pointed at the same replica fleet
// with cache-awareness on or off, to measure the p99 delta the
// prefix-routing policy actually buys — without a second codebase.
class RoutingPolicy {
 public:
  RoutingPolicy(PrefixTrie& trie, ReplicaPool& pool, bool cache_aware = true);

  std::optional<RouteDecision> Route(const std::vector<TokenId>& prompt_tokens);

  // Called after a request completes so the trie reflects what the
  // replica now has cached (its prompt + generated continuation). A
  // no-op in baseline mode since nothing ever reads the trie.
  void RecordCompletion(const std::vector<TokenId>& full_sequence,
                         ReplicaId replica_id);

 private:
  std::optional<RouteDecision> RouteRoundRobin();

  PrefixTrie& trie_;
  ReplicaPool& pool_;
  bool cache_aware_;
  std::atomic<std::size_t> round_robin_cursor_{0};
};

}  // namespace car
