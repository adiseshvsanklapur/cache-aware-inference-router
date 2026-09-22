#pragma once

#include <boost/asio/awaitable.hpp>
#include <boost/asio/io_context.hpp>
#include <chrono>
#include <cstdint>
#include <string>

namespace car {

struct HttpResponse {
  int status{0};
  std::string body;
  // Value of the X-Car-Route-Us response header (routing-decision-only
  // latency in microseconds), or -1 if absent (e.g. the direct-engine
  // path, which doesn't go through the router).
  std::int64_t routing_us{-1};
  // True if X-Car-Cache: hit was present (router responses only).
  bool cache_hit{false};
  bool ok() const { return status >= 200 && status < 300; }
};

// Thin async HTTP/1.1 client wrapper over Boost.Beast, used by the
// router to forward requests to vLLM replicas. One HttpClient per
// io_context; connections are opened per-request (no pooling yet —
// see README "Future work").
class HttpClient {
 public:
  explicit HttpClient(boost::asio::io_context& ioc);

  boost::asio::awaitable<HttpResponse> Post(const std::string& host,
                                             std::uint16_t port,
                                             const std::string& target,
                                             const std::string& body,
                                             std::chrono::milliseconds timeout);

 private:
  boost::asio::io_context& ioc_;
};

}  // namespace car
