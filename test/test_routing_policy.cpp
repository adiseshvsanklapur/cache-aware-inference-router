#include <catch2/catch_test_macros.hpp>

#include "car/routing_policy.hpp"

using namespace car;

namespace {
std::vector<ReplicaConfig> TwoReplicas() {
  return {
      ReplicaConfig{0, "127.0.0.1", 9000},
      ReplicaConfig{1, "127.0.0.1", 9001},
  };
}

std::vector<TokenId> LongPrompt(TokenId seed) {
  std::vector<TokenId> tokens;
  for (int i = 0; i < 20; ++i) tokens.push_back(seed + i);
  return tokens;
}
}  // namespace

TEST_CASE("routes to least loaded when trie is empty", "[routing_policy]") {
  ReplicaPool pool(TwoReplicas());
  PrefixTrie trie;
  RoutingPolicy routing(trie, pool);

  auto decision = routing.Route(LongPrompt(100));
  REQUIRE(decision.has_value());
  CHECK(decision->reason == RouteReason::kLeastLoadedFallback);
}

TEST_CASE("routes to replica with matching long prefix", "[routing_policy]") {
  ReplicaPool pool(TwoReplicas());
  PrefixTrie trie;
  RoutingPolicy routing(trie, pool);

  auto prompt = LongPrompt(200);
  routing.RecordCompletion(prompt, /*replica_id=*/1);

  auto decision = routing.Route(prompt);
  REQUIRE(decision.has_value());
  CHECK(decision->reason == RouteReason::kPrefixHit);
  CHECK(decision->replica_id == 1);
}

TEST_CASE("short prefix match is ignored in favor of least loaded",
          "[routing_policy]") {
  ReplicaPool pool(TwoReplicas());
  PrefixTrie trie;
  RoutingPolicy routing(trie, pool);

  std::vector<TokenId> short_prompt{1, 2, 3};
  routing.RecordCompletion(short_prompt, /*replica_id=*/1);
  pool.Get(1)->OnRequestStart();  // make replica 1 busier

  auto decision = routing.Route(short_prompt);
  REQUIRE(decision.has_value());
  CHECK(decision->reason == RouteReason::kLeastLoadedFallback);
  CHECK(decision->replica_id == 0);
}

TEST_CASE("falls back when cached replica is unhealthy", "[routing_policy]") {
  ReplicaPool pool(TwoReplicas());
  PrefixTrie trie;
  RoutingPolicy routing(trie, pool);

  auto prompt = LongPrompt(300);
  routing.RecordCompletion(prompt, /*replica_id=*/1);
  pool.Get(1)->SetHealth(ReplicaHealth::kUnreachable);

  auto decision = routing.Route(prompt);
  REQUIRE(decision.has_value());
  CHECK(decision->reason == RouteReason::kLeastLoadedFallback);
  CHECK(decision->replica_id == 0);
}

TEST_CASE("no healthy replicas yields nullopt", "[routing_policy]") {
  ReplicaPool pool(TwoReplicas());
  PrefixTrie trie;
  RoutingPolicy routing(trie, pool);
  for (auto* r : pool.HealthyReplicas()) r->SetHealth(ReplicaHealth::kUnreachable);

  CHECK_FALSE(routing.Route(LongPrompt(400)).has_value());
}

TEST_CASE("baseline mode ignores prefix matches and round robins",
          "[routing_policy]") {
  ReplicaPool pool(TwoReplicas());
  PrefixTrie trie;
  RoutingPolicy routing(trie, pool, /*cache_aware=*/false);

  auto prompt = LongPrompt(500);
  routing.RecordCompletion(prompt, /*replica_id=*/1);  // should be ignored

  auto first = routing.Route(prompt);
  auto second = routing.Route(prompt);
  REQUIRE(first.has_value());
  REQUIRE(second.has_value());
  CHECK(first->reason == RouteReason::kRoundRobinBaseline);
  CHECK(second->reason == RouteReason::kRoundRobinBaseline);
  CHECK(first->replica_id != second->replica_id);
}

TEST_CASE("baseline mode yields nullopt when no replicas healthy",
          "[routing_policy]") {
  ReplicaPool pool(TwoReplicas());
  PrefixTrie trie;
  RoutingPolicy routing(trie, pool, /*cache_aware=*/false);
  for (auto* r : pool.HealthyReplicas()) r->SetHealth(ReplicaHealth::kUnreachable);

  CHECK_FALSE(routing.Route(LongPrompt(600)).has_value());
}
