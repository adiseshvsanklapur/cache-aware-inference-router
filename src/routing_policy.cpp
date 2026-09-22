#include "car/routing_policy.hpp"

namespace car {

RoutingPolicy::RoutingPolicy(PrefixTrie& trie, ReplicaPool& pool, bool cache_aware)
    : trie_(trie), pool_(pool), cache_aware_(cache_aware) {}

std::optional<RouteDecision> RoutingPolicy::Route(
    const std::vector<TokenId>& prompt_tokens) {
  if (!cache_aware_) {
    return RouteRoundRobin();
  }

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

std::optional<RouteDecision> RoutingPolicy::RouteRoundRobin() {
  auto healthy = pool_.HealthyReplicas();
  if (healthy.empty()) return std::nullopt;
  auto idx = round_robin_cursor_.fetch_add(1, std::memory_order_relaxed) % healthy.size();
  return RouteDecision{healthy[idx]->id(), RouteReason::kRoundRobinBaseline, 0};
}

void RoutingPolicy::RecordCompletion(const std::vector<TokenId>& full_sequence,
                                      ReplicaId replica_id) {
  if (!cache_aware_) return;
  trie_.Insert(full_sequence, replica_id);
}

}  // namespace car
