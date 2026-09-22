#include "car/upstream_client.hpp"

namespace car {

namespace {
constexpr auto kUpstreamTimeout = std::chrono::seconds(30);
}

UpstreamClient::UpstreamClient(boost::asio::io_context& ioc) : client_(ioc) {}

boost::asio::awaitable<HttpResponse> UpstreamClient::Forward(
    const ReplicaConfig& replica, const std::string& path,
    const std::string& body) {
  co_return co_await client_.Post(replica.host, replica.port, path, body,
                                   kUpstreamTimeout);
}

}  // namespace car
