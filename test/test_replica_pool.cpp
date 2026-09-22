#include <catch2/catch_test_macros.hpp>

#include "car/replica_pool.hpp"

using namespace car;

namespace {
std::vector<ReplicaConfig> ThreeReplicas() {
  return {
      ReplicaConfig{0, "127.0.0.1", 9000},
      ReplicaConfig{1, "127.0.0.1", 9001},
      ReplicaConfig{2, "127.0.0.1", 9002},
  };
}
}  // namespace

TEST_CASE("least loaded picks replica with fewest in-flight requests",
          "[replica_pool]") {
  ReplicaPool pool(ThreeReplicas());
  pool.Get(0)->OnRequestStart();
  pool.Get(0)->OnRequestStart();
  pool.Get(1)->OnRequestStart();

  Replica* pick = pool.LeastLoaded();
  REQUIRE(pick != nullptr);
  CHECK(pick->id() == 2);
}

TEST_CASE("unhealthy replicas are excluded from least loaded", "[replica_pool]") {
  ReplicaPool pool(ThreeReplicas());
  pool.Get(0)->SetHealth(ReplicaHealth::kUnreachable);
  pool.Get(1)->SetHealth(ReplicaHealth::kUnreachable);

  Replica* pick = pool.LeastLoaded();
  REQUIRE(pick != nullptr);
  CHECK(pick->id() == 2);
}

TEST_CASE("all unhealthy yields nullptr", "[replica_pool]") {
  ReplicaPool pool(ThreeReplicas());
  for (auto* r : pool.HealthyReplicas()) r->SetHealth(ReplicaHealth::kUnreachable);

  CHECK(pool.LeastLoaded() == nullptr);
}

TEST_CASE("get returns nullptr for unknown id", "[replica_pool]") {
  ReplicaPool pool(ThreeReplicas());
  CHECK(pool.Get(999) == nullptr);
}
