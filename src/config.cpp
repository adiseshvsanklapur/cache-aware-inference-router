#include "car/config.hpp"

#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace car {

RouterConfig RouterConfig::LoadFromFile(const std::string& path) {
  std::ifstream in(path);
  if (!in) {
    throw std::runtime_error("cannot open config file: " + path);
  }

  nlohmann::json j;
  in >> j;

  RouterConfig cfg;
  cfg.listen_host = j.value("listen_host", cfg.listen_host);
  cfg.listen_port = j.value("listen_port", cfg.listen_port);
  cfg.worker_threads = j.value("worker_threads", cfg.worker_threads);
  cfg.cache_aware = j.value("cache_aware", cfg.cache_aware);
  if (j.contains("cache_ttl_ms")) {
    cfg.cache_ttl = std::chrono::milliseconds(j.at("cache_ttl_ms").get<long long>());
  }

  if (!j.contains("replicas") || !j.at("replicas").is_array()) {
    throw std::runtime_error("config must contain a non-empty 'replicas' array");
  }

  ReplicaId next_id = 0;
  for (const auto& r : j.at("replicas")) {
    ReplicaConfig rc;
    rc.id = next_id++;
    rc.host = r.at("host").get<std::string>();
    rc.port = r.at("port").get<std::uint16_t>();
    cfg.replicas.push_back(std::move(rc));
  }
  if (cfg.replicas.empty()) {
    throw std::runtime_error("config 'replicas' array must not be empty");
  }

  return cfg;
}

}  // namespace car
