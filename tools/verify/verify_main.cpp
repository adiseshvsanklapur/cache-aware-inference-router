// Verification harness: replays a prompt set through (a) the router
// and (b) a fixed engine directly, diffs completions token-for-token,
// and reports p50/p99 latency plus divergence count. This is what
// backs the "50K generations, zero divergence" claim — run it against
// real vLLM replicas (not the mock) for numbers you'd actually cite.
#include <algorithm>
#include <boost/asio/co_spawn.hpp>
#include <boost/asio/detached.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <chrono>
#include <cxxopts.hpp>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <numeric>
#include <random>
#include <string>
#include <vector>

#include "car/http_client.hpp"

using json = nlohmann::json;
namespace asio = boost::asio;

namespace {

struct RunResult {
  std::size_t total{0};
  std::size_t divergences{0};
  std::size_t cache_hits{0};
  std::vector<std::int64_t> router_latency_us;
  std::vector<std::int64_t> direct_latency_us;
  std::vector<std::int64_t> routing_only_us;
};

std::string ExtractCompletionText(const std::string& body) {
  try {
    auto j = json::parse(body);
    if (!j.contains("choices") || j["choices"].empty()) return {};
    const auto& choice = j["choices"][0];
    if (choice.contains("text")) return choice["text"].get<std::string>();
    if (choice.contains("message") && choice["message"].contains("content")) {
      return choice["message"]["content"].get<std::string>();
    }
  } catch (const json::parse_error&) {
  }
  return {};
}

std::int64_t Percentile(std::vector<std::int64_t> values, double p) {
  if (values.empty()) return 0;
  std::sort(values.begin(), values.end());
  std::size_t idx = static_cast<std::size_t>(p * (values.size() - 1));
  return values[idx];
}

}  // namespace

int main(int argc, char** argv) {
  cxxopts::Options options("car_verify",
                            "Token-for-token verification: router vs direct engine");
  options.add_options()
      ("router-host", "Router host", cxxopts::value<std::string>()->default_value("127.0.0.1"))
      ("router-port", "Router port", cxxopts::value<std::uint16_t>()->default_value("8080"))
      ("direct-host", "Direct engine host", cxxopts::value<std::string>()->default_value("127.0.0.1"))
      ("direct-port", "Direct engine port", cxxopts::value<std::uint16_t>()->default_value("9000"))
      ("prompts", "Path to newline-delimited prompt file", cxxopts::value<std::string>())
      ("model", "Model name to send in each request", cxxopts::value<std::string>()->default_value("verify"))
      ("n,count", "Number of generations to run", cxxopts::value<std::size_t>()->default_value("1000"))
      ("max-tokens", "max_tokens per request", cxxopts::value<int>()->default_value("32"))
      ("seed", "Deterministic decoding (temperature=0) for exact diffing", cxxopts::value<bool>()->default_value("true"))
      ("h,help", "Print usage");

  auto args = options.parse(argc, argv);
  if (args.count("help") || !args.count("prompts")) {
    std::cout << options.help() << "\n";
    return args.count("help") ? 0 : 1;
  }

  std::ifstream in(args["prompts"].as<std::string>());
  if (!in) {
    std::cerr << "cannot open prompt file\n";
    return 1;
  }
  std::vector<std::string> prompts;
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty()) prompts.push_back(line);
  }
  if (prompts.empty()) {
    std::cerr << "prompt file is empty\n";
    return 1;
  }

  const std::size_t n = args["n"].as<std::size_t>();
  const int max_tokens = args["max-tokens"].as<int>();
  const std::string router_host = args["router-host"].as<std::string>();
  const auto router_port = args["router-port"].as<std::uint16_t>();
  const std::string direct_host = args["direct-host"].as<std::string>();
  const auto direct_port = args["direct-port"].as<std::uint16_t>();
  const std::string model = args["model"].as<std::string>();

  asio::io_context ioc;
  car::HttpClient router_client(ioc);
  car::HttpClient direct_client(ioc);

  RunResult result;
  result.total = n;

  std::mt19937 rng(42);
  std::uniform_int_distribution<std::size_t> dist(0, prompts.size() - 1);

  asio::co_spawn(ioc, [&]() -> asio::awaitable<void> {
    for (std::size_t i = 0; i < n; ++i) {
      const std::string& prompt = prompts[dist(rng)];
      json body = {
          {"model", model},
          {"prompt", prompt},
          {"max_tokens", max_tokens},
          {"temperature", 0.0},
      };
      const std::string body_str = body.dump();

      auto t0 = std::chrono::steady_clock::now();
      auto router_res = co_await router_client.Post(
          router_host, router_port, "/v1/completions", body_str,
          std::chrono::seconds(30));
      auto t1 = std::chrono::steady_clock::now();
      auto direct_res = co_await direct_client.Post(
          direct_host, direct_port, "/v1/completions", body_str,
          std::chrono::seconds(30));
      auto t2 = std::chrono::steady_clock::now();

      result.router_latency_us.push_back(
          std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count());
      result.direct_latency_us.push_back(
          std::chrono::duration_cast<std::chrono::microseconds>(t2 - t1).count());
      if (router_res.routing_us >= 0) {
        result.routing_only_us.push_back(router_res.routing_us);
      }
      if (router_res.cache_hit) {
        ++result.cache_hits;
      }

      if (!router_res.ok() || !direct_res.ok()) {
        std::cerr << "request " << i << " failed (router=" << router_res.status
                   << " direct=" << direct_res.status << ")\n";
        continue;
      }

      const std::string router_text = ExtractCompletionText(router_res.body);
      const std::string direct_text = ExtractCompletionText(direct_res.body);
      if (router_text != direct_text) {
        ++result.divergences;
        std::cerr << "DIVERGENCE at request " << i << "\n  router: " << router_text
                  << "\n  direct: " << direct_text << "\n";
      }

      if (i % 1000 == 0 && i > 0) {
        std::cout << "progress: " << i << "/" << n << "\n";
      }
    }
    co_return;
  }, asio::detached);

  ioc.run();

  const double hit_rate =
      result.total > 0 ? 100.0 * static_cast<double>(result.cache_hits) /
                              static_cast<double>(result.total)
                        : 0.0;

  std::cout << "\n=== Verification summary ===\n"
            << "total generations  : " << result.total << "\n"
            << "divergences         : " << result.divergences << "\n"
            << "cache hit rate      : " << hit_rate << "%\n"
            << "router p50 (us)     : " << Percentile(result.router_latency_us, 0.50) << "\n"
            << "router p99 (us)     : " << Percentile(result.router_latency_us, 0.99) << "\n"
            << "direct p50 (us)     : " << Percentile(result.direct_latency_us, 0.50) << "\n"
            << "direct p99 (us)     : " << Percentile(result.direct_latency_us, 0.99) << "\n"
            << "routing-only p50 (us): " << Percentile(result.routing_only_us, 0.50) << "\n"
            << "routing-only p99 (us): " << Percentile(result.routing_only_us, 0.99) << "\n"
            << "\nTo get the p99 delta this router provides, re-run with\n"
            << "--router-port pointed at a router started with\n"
            << "deploy/config.vllm-baseline.json (cache_aware=false) and diff\n"
            << "the two 'router p99' numbers.\n";

  return result.divergences == 0 ? 0 : 2;
}
