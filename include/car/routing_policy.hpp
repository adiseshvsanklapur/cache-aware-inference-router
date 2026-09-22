#pragma once

#include <vector>

#include "car/prefix_trie.hpp"
#include "car/replica_pool.hpp"

namespace car {

enum class RouteReason { kPrefixHit, kLeastLoadedFallback };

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
class RoutingPolicy {
 public:
  RoutingPolicy(PrefixTrie& trie, ReplicaPool& pool);

  std::optional<RouteDecision> Route(const std::vector<TokenId>& prompt_tokens);

  // Called after a request completes so the trie reflects what the
  // replica now has cached (its prompt + generated continuation).
  void RecordCompletion(const std::vector<TokenId>& full_sequence,
                         ReplicaId replica_id);

 private:
  PrefixTrie& trie_;
  ReplicaPool& pool_;
};

}  // namespace car
