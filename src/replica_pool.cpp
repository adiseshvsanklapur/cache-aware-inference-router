#include "car/replica_pool.hpp"

#include <algorithm>
#include <limits>

namespace car {

ReplicaPool::ReplicaPool(std::vector<ReplicaConfig> configs) {
  for (auto& cfg : configs) {
    replicas_.push_back(std::make_unique<Replica>(std::move(cfg)));
  }
}

std::vector<Replica*> ReplicaPool::HealthyReplicas() const {
  std::lock_guard lock(mutex_);
  std::vector<Replica*> out;
  out.reserve(replicas_.size());
  for (auto& r : replicas_) {
    if (r->health() == ReplicaHealth::kHealthy) out.push_back(r.get());
  }
  return out;
}

Replica* ReplicaPool::Get(ReplicaId id) const {
  std::lock_guard lock(mutex_);
  for (auto& r : replicas_) {
    if (r->id() == id) return r.get();
  }
  return nullptr;
}

Replica* ReplicaPool::LeastLoaded() const {
  std::lock_guard lock(mutex_);
  Replica* best = nullptr;
  int best_load = std::numeric_limits<int>::max();
  for (auto& r : replicas_) {
    if (r->health() != ReplicaHealth::kHealthy) continue;
    if (r->in_flight() < best_load) {
      best_load = r->in_flight();
      best = r.get();
    }
  }
  return best;
}

}  // namespace car
