#pragma once

#include <boost/asio/awaitable.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <memory>

#include "car/config.hpp"
#include "car/replica_pool.hpp"
#include "car/routing_policy.hpp"
#include "car/tokenizer.hpp"
#include "car/upstream_client.hpp"

namespace car {

// Accepts client connections speaking the OpenAI /v1/completions and
// /v1/chat/completions API, extracts the prompt, asks RoutingPolicy
// which replica to use, forwards the request there, and relays the
// response back verbatim. Also serves GET /healthz and GET /metrics.
class OpenAiProxyServer {
 public:
  OpenAiProxyServer(boost::asio::io_context& ioc, RouterConfig config,
                     ReplicaPool& pool, RoutingPolicy& routing,
                     Tokenizer& tokenizer);

  void Run();

 private:
  boost::asio::awaitable<void> Listen();
  boost::asio::awaitable<void> HandleConnection(boost::asio::ip::tcp::socket socket);

  boost::asio::io_context& ioc_;
  RouterConfig config_;
  ReplicaPool& pool_;
  RoutingPolicy& routing_;
  Tokenizer& tokenizer_;
  UpstreamClient upstream_;
};

}  // namespace car
