#pragma once

#include <boost/asio/awaitable.hpp>
#include <boost/asio/io_context.hpp>
#include <string>

#include "car/http_client.hpp"
#include "car/replica_pool.hpp"

namespace car {

// Forwards an already-validated OpenAI-style request body to a chosen
// replica's /v1/completions or /v1/chat/completions endpoint.
class UpstreamClient {
 public:
  explicit UpstreamClient(boost::asio::io_context& ioc);

  boost::asio::awaitable<HttpResponse> Forward(const ReplicaConfig& replica,
                                                const std::string& path,
                                                const std::string& body);

 private:
  HttpClient client_;
};

}  // namespace car
