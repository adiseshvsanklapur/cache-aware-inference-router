#include "car/openai_proxy.hpp"

#include <boost/asio/co_spawn.hpp>
#include <boost/asio/detached.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <chrono>
#include <iostream>
#include <nlohmann/json.hpp>

#include "car/metrics.hpp"

namespace car {

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
using tcp = asio::ip::tcp;
using json = nlohmann::json;

namespace {

// Extracts the text to tokenize for prefix matching from either a
// /v1/completions body ("prompt") or a /v1/chat/completions body
// ("messages"), concatenating message contents in order.
std::string ExtractPromptText(const json& body) {
  if (body.contains("prompt") && body.at("prompt").is_string()) {
    return body.at("prompt").get<std::string>();
  }
  if (body.contains("messages") && body.at("messages").is_array()) {
    std::string out;
    for (const auto& msg : body.at("messages")) {
      if (msg.contains("content") && msg.at("content").is_string()) {
        out += msg.at("content").get<std::string>();
        out += '\n';
      }
    }
    return out;
  }
  return {};
}

http::response<http::string_body> MakeJsonResponse(
    http::status status, const std::string& body, unsigned version) {
  http::response<http::string_body> res{status, version};
  res.set(http::field::content_type, "application/json");
  res.body() = body;
  res.prepare_payload();
  return res;
}

}  // namespace

OpenAiProxyServer::OpenAiProxyServer(asio::io_context& ioc, RouterConfig config,
                                      ReplicaPool& pool, RoutingPolicy& routing,
                                      Tokenizer& tokenizer)
    : ioc_(ioc),
      config_(std::move(config)),
      pool_(pool),
      routing_(routing),
      tokenizer_(tokenizer),
      upstream_(ioc) {}

void OpenAiProxyServer::Run() {
  asio::co_spawn(ioc_, Listen(), asio::detached);
}

asio::awaitable<void> OpenAiProxyServer::Listen() {
  auto executor = co_await asio::this_coro::executor;
  tcp::acceptor acceptor(executor,
                          {asio::ip::make_address(config_.listen_host),
                           config_.listen_port});
  std::cout << "car_router listening on " << config_.listen_host << ":"
            << config_.listen_port << " with " << pool_.size()
            << " replica(s)\n";

  while (true) {
    tcp::socket socket = co_await acceptor.async_accept(asio::use_awaitable);
    asio::co_spawn(ioc_, HandleConnection(std::move(socket)), asio::detached);
  }
}

asio::awaitable<void> OpenAiProxyServer::HandleConnection(tcp::socket socket) {
  beast::tcp_stream stream(std::move(socket));
  beast::flat_buffer buffer;

  try {
    http::request<http::string_body> req;
    co_await http::async_read(stream, buffer, req, asio::use_awaitable);

    const auto target = std::string(req.target());
    const auto start = std::chrono::steady_clock::now();

    if (req.method() == http::verb::get && target == "/healthz") {
      auto res = MakeJsonResponse(http::status::ok, R"({"status":"ok"})", req.version());
      co_await http::async_write(stream, res, asio::use_awaitable);
      co_return;
    }
    if (req.method() == http::verb::get && target == "/metrics") {
      http::response<http::string_body> res{http::status::ok, req.version()};
      res.set(http::field::content_type, "text/plain; version=0.0.4");
      res.body() = Metrics::Instance().RenderPrometheus();
      res.prepare_payload();
      co_await http::async_write(stream, res, asio::use_awaitable);
      co_return;
    }

    if (req.method() != http::verb::post ||
        (target != "/v1/completions" && target != "/v1/chat/completions")) {
      auto res = MakeJsonResponse(http::status::not_found,
                                   R"({"error":"not found"})", req.version());
      co_await http::async_write(stream, res, asio::use_awaitable);
      co_return;
    }

    json body;
    bool invalid_json = false;
    try {
      body = json::parse(req.body());
    } catch (const json::parse_error&) {
      invalid_json = true;
    }
    if (invalid_json) {
      auto res = MakeJsonResponse(http::status::bad_request,
                                   R"({"error":"invalid json"})", req.version());
      co_await http::async_write(stream, res, asio::use_awaitable);
      co_return;
    }

    const std::string prompt_text = ExtractPromptText(body);
    const auto tokens = tokenizer_.Encode(prompt_text);

    const auto route_start = std::chrono::steady_clock::now();
    auto decision = routing_.Route(tokens);
    const auto routing_us = std::chrono::duration_cast<std::chrono::microseconds>(
                                 std::chrono::steady_clock::now() - route_start)
                                 .count();
    if (!decision) {
      Metrics::Instance().RecordFailure();
      auto res = MakeJsonResponse(http::status::service_unavailable,
                                   R"({"error":"no healthy replica available"})",
                                   req.version());
      co_await http::async_write(stream, res, asio::use_awaitable);
      co_return;
    }

    Replica* replica = pool_.Get(decision->replica_id);
    replica->OnRequestStart();
    auto upstream_res = co_await upstream_.Forward(replica->config(), target, req.body());
    replica->OnRequestEnd();

    const bool cache_hit = decision->reason == RouteReason::kPrefixHit;
    const auto elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(
                                 std::chrono::steady_clock::now() - start)
                                 .count();
    Metrics::Instance().RecordRequest(cache_hit, elapsed_us, routing_us);

    if (!upstream_res.ok()) {
      Metrics::Instance().RecordFailure();
    } else {
      // Record the full prompt+completion so a follow-up request
      // sharing this prefix routes back to the same replica.
      try {
        json resp_json = json::parse(upstream_res.body);
        std::string completion_text;
        if (resp_json.contains("choices") && resp_json.at("choices").is_array() &&
            !resp_json.at("choices").empty()) {
          const auto& choice = resp_json.at("choices")[0];
          if (choice.contains("text")) {
            completion_text = choice.at("text").get<std::string>();
          } else if (choice.contains("message") &&
                     choice.at("message").contains("content")) {
            completion_text = choice.at("message").at("content").get<std::string>();
          }
        }
        // Separator prevents the prompt's last word and the
        // completion's first word from merging into a single token,
        // which would shift every trie node past the prompt boundary
        // and undercount the prefix match on the next lookup.
        auto full_tokens = tokenizer_.Encode(prompt_text + " " + completion_text);
        routing_.RecordCompletion(full_tokens, replica->id());
      } catch (const json::parse_error&) {
        // Upstream returned a non-JSON or streamed body we can't
        // parse for cache bookkeeping; the request itself still
        // succeeds for the client.
      }
    }

    http::response<http::string_body> res{
        static_cast<http::status>(upstream_res.status ? upstream_res.status : 502),
        req.version()};
    res.set(http::field::content_type, "application/json");
    res.set("X-Car-Replica", std::to_string(replica->id()));
    res.set("X-Car-Cache", cache_hit ? "hit" : "miss");
    res.set("X-Car-Route-Us", std::to_string(routing_us));
    res.body() = upstream_res.body;
    res.prepare_payload();
    co_await http::async_write(stream, res, asio::use_awaitable);
  } catch (const std::exception& e) {
    std::cerr << "connection error: " << e.what() << "\n";
  }

  beast::error_code ec;
  stream.socket().shutdown(tcp::socket::shutdown_send, ec);
}

}  // namespace car
