#include "car/metrics.hpp"

#include <sstream>

namespace car {

Metrics& Metrics::Instance() {
  static Metrics instance;
  return instance;
}

void Metrics::RecordRequest(bool cache_hit, std::int64_t latency_us,
                             std::int64_t routing_us) {
  total_requests_.fetch_add(1, std::memory_order_relaxed);
  if (cache_hit) cache_hits_.fetch_add(1, std::memory_order_relaxed);
  total_latency_us_.fetch_add(latency_us, std::memory_order_relaxed);
  total_routing_us_.fetch_add(routing_us, std::memory_order_relaxed);

  auto prev = max_routing_us_.load(std::memory_order_relaxed);
  while (routing_us > static_cast<std::int64_t>(prev) &&
         !max_routing_us_.compare_exchange_weak(prev, routing_us,
                                                 std::memory_order_relaxed)) {
  }
}

void Metrics::RecordFailure() {
  failures_.fetch_add(1, std::memory_order_relaxed);
}

std::string Metrics::RenderPrometheus() const {
  const auto total = total_requests_.load(std::memory_order_relaxed);
  const auto hits = cache_hits_.load(std::memory_order_relaxed);
  const auto failures = failures_.load(std::memory_order_relaxed);
  const auto latency_us = total_latency_us_.load(std::memory_order_relaxed);
  const auto routing_us = total_routing_us_.load(std::memory_order_relaxed);
  const auto max_routing = max_routing_us_.load(std::memory_order_relaxed);

  std::ostringstream out;
  out << "# HELP car_requests_total Total requests routed\n"
      << "# TYPE car_requests_total counter\n"
      << "car_requests_total " << total << "\n"
      << "# HELP car_cache_hits_total Requests routed via prefix cache hit\n"
      << "# TYPE car_cache_hits_total counter\n"
      << "car_cache_hits_total " << hits << "\n"
      << "# HELP car_failures_total Requests that failed upstream\n"
      << "# TYPE car_failures_total counter\n"
      << "car_failures_total " << failures << "\n"
      << "# HELP car_latency_us_total Sum of router-observed end-to-end latency (us)\n"
      << "# TYPE car_latency_us_total counter\n"
      << "car_latency_us_total " << latency_us << "\n"
      << "# HELP car_routing_us_total Sum of routing-decision-only latency (us), excludes upstream generation\n"
      << "# TYPE car_routing_us_total counter\n"
      << "car_routing_us_total " << routing_us << "\n"
      << "# HELP car_routing_us_max Max observed routing-decision-only latency (us)\n"
      << "# TYPE car_routing_us_max gauge\n"
      << "car_routing_us_max " << max_routing << "\n";
  return out.str();
}

}  // namespace car
