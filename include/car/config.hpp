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

  // Loads replica list + settings from a JSON config file. Throws
  // std::runtime_error on malformed input.
  static RouterConfig LoadFromFile(const std::string& path);
};

}  // namespace car
