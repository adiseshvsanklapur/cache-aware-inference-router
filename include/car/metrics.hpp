#pragma once

#include <atomic>
#include <cstdint>
#include <string>

namespace car {

// Process-wide counters exposed via GET /metrics in Prometheus text
// format. Kept deliberately simple (atomics, no histograms library)
// since p99 latency is measured by the verification harness, not
// derived from router-side counters.
class Metrics {
 public:
  static Metrics& Instance();

  void RecordRequest(bool cache_hit, std::int64_t latency_us);
  void RecordFailure();

  std::string RenderPrometheus() const;

 private:
  Metrics() = default;

  std::atomic<std::uint64_t> total_requests_{0};
  std::atomic<std::uint64_t> cache_hits_{0};
  std::atomic<std::uint64_t> failures_{0};
  std::atomic<std::uint64_t> total_latency_us_{0};
};

}  // namespace car
