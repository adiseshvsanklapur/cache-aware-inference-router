#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include "car/replica_pool.hpp"

namespace car {

struct RouterConfig {
  std::string listen_host{"0.0.0.0"};
  std::uint16_t listen_port{8080};
  std::vector<ReplicaConfig> replicas;
  std::chrono::milliseconds cache_ttl{std::chrono::minutes(5)};
  int worker_threads{4};

  // When false, routing ignores the prefix trie entirely and falls
  // back to plain round robin. Used to run the same router binary
  // against the same replica fleet as a baseline for measuring the
  // latency/hit-rate delta the cache-aware policy provides.
  bool cache_aware{true};

  // Loads replica list + settings from a JSON config file. Throws
  // std::runtime_error on malformed input.
  static RouterConfig LoadFromFile(const std::string& path);
};

}  // namespace car
