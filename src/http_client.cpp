#include "car/http_client.hpp"

#include <boost/asio/connect.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/asio/experimental/awaitable_operators.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>

namespace car {

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
using tcp = asio::ip::tcp;
using namespace asio::experimental::awaitable_operators;

HttpClient::HttpClient(asio::io_context& ioc) : ioc_(ioc) {}

asio::awaitable<HttpResponse> HttpClient::Post(
    const std::string& host, std::uint16_t port, const std::string& target,
    const std::string& body, std::chrono::milliseconds timeout) {
  auto executor = co_await asio::this_coro::executor;
  tcp::resolver resolver(executor);
  beast::tcp_stream stream(executor);

  try {
    stream.expires_after(timeout);
    auto endpoints =
        co_await resolver.async_resolve(host, std::to_string(port), asio::use_awaitable);
    co_await stream.async_connect(endpoints, asio::use_awaitable);

    http::request<http::string_body> req{http::verb::post, target, 11};
    req.set(http::field::host, host);
    req.set(http::field::content_type, "application/json");
    req.body() = body;
    req.prepare_payload();

    stream.expires_after(timeout);
    co_await http::async_write(stream, req, asio::use_awaitable);

    beast::flat_buffer buffer;
    http::response<http::string_body> res;
    co_await http::async_read(stream, buffer, res, asio::use_awaitable);

    beast::error_code ec;
    stream.socket().shutdown(tcp::socket::shutdown_both, ec);

    std::int64_t routing_us = -1;
    if (auto it = res.find("X-Car-Route-Us"); it != res.end()) {
      try {
        routing_us = std::stoll(std::string(it->value()));
      } catch (const std::exception&) {
      }
    }
    const bool cache_hit = res.find("X-Car-Cache") != res.end() &&
                            res.at("X-Car-Cache") == "hit";

    co_return HttpResponse{static_cast<int>(res.result_int()), std::move(res.body()),
                            routing_us, cache_hit};
  } catch (const std::exception&) {
    co_return HttpResponse{0, "upstream request failed"};
  }
}

}  // namespace car
