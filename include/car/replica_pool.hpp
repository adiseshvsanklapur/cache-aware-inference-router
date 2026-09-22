#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "car/prefix_trie.hpp"

namespace car {

enum class ReplicaHealth { kHealthy, kDraining, kUnreachable };

struct ReplicaConfig {
  ReplicaId id{};
  std::string host;
  std::uint16_t port{};

  std::string BaseUrl() const { return "http://" + host + ":" + std::to_string(port); }
};

// Tracks live state (load, health) for one vLLM replica in the fleet.
// In-flight-request count is the load signal used for least-loaded
// fallback when no cached replica is found.
class Replica {
 public:
  explicit Replica(ReplicaConfig config) : config_(std::move(config)) {}

  const ReplicaConfig& config() const { return config_; }
  ReplicaId id() const { return config_.id; }

  int in_flight() const { return in_flight_.load(std::memory_order_relaxed); }
  void OnRequestStart() { in_flight_.fetch_add(1, std::memory_order_relaxed); }
  void OnRequestEnd() { in_flight_.fetch_sub(1, std::memory_order_relaxed); }

  ReplicaHealth health() const { return health_.load(std::memory_order_relaxed); }
  void SetHealth(ReplicaHealth h) { health_.store(h, std::memory_order_relaxed); }

 private:
  ReplicaConfig config_;
  std::atomic<int> in_flight_{0};
  std::atomic<ReplicaHealth> health_{ReplicaHealth::kHealthy};
};

// Owns the set of replicas in the fleet. Thread-safe for concurrent
// reads (routing) with infrequent writes (fleet membership changes).
class ReplicaPool {
 public:
  explicit ReplicaPool(std::vector<ReplicaConfig> configs);

  std::vector<Replica*> HealthyReplicas() const;
  Replica* Get(ReplicaId id) const;
  std::size_t size() const { return replicas_.size(); }

  // Picks the healthy replica with the fewest in-flight requests.
  // Returns nullptr if no replica is healthy.
  Replica* LeastLoaded() const;

 private:
  mutable std::mutex mutex_;
  std::vector<std::unique_ptr<Replica>> replicas_;
};

}  // namespace car
