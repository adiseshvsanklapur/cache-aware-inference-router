#include "car/routing_policy.hpp"

namespace car {

RoutingPolicy::RoutingPolicy(PrefixTrie& trie, ReplicaPool& pool)
    : trie_(trie), pool_(pool) {}

std::optional<RouteDecision> RoutingPolicy::Route(
    const std::vector<TokenId>& prompt_tokens) {
  if (auto match = trie_.LongestPrefixMatch(prompt_tokens);
      match && match->matched_tokens >= kMinPrefixMatchTokens) {
    if (Replica* r = pool_.Get(match->replica_id);
        r != nullptr && r->health() == ReplicaHealth::kHealthy) {
      return RouteDecision{match->replica_id, RouteReason::kPrefixHit,
                            match->matched_tokens};
    }
    // Cached replica is gone or unhealthy; the trie entry is stale,
    // fall through to least-loaded below rather than erroring out.
  }

  if (Replica* r = pool_.LeastLoaded(); r != nullptr) {
    return RouteDecision{r->id(), RouteReason::kLeastLoadedFallback, 0};
  }
  return std::nullopt;
}

void RoutingPolicy::RecordCompletion(const std::vector<TokenId>& full_sequence,
                                      ReplicaId replica_id) {
  trie_.Insert(full_sequence, replica_id);
}

}  // namespace car
