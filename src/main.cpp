#include <boost/asio/io_context.hpp>
#include <boost/asio/signal_set.hpp>
#include <cxxopts.hpp>
#include <iostream>
#include <thread>
#include <vector>

#include "car/config.hpp"
#include "car/openai_proxy.hpp"
#include "car/prefix_trie.hpp"
#include "car/replica_pool.hpp"
#include "car/routing_policy.hpp"
#include "car/tokenizer.hpp"

int main(int argc, char** argv) {
  cxxopts::Options options("car_router",
                            "Cache-aware inference router for vLLM fleets");
  options.add_options()("c,config", "Path to router config JSON",
                         cxxopts::value<std::string>()->default_value("config.json"))(
      "h,help", "Print usage");

  auto args = options.parse(argc, argv);
  if (args.count("help")) {
    std::cout << options.help() << "\n";
    return 0;
  }

  car::RouterConfig config;
  try {
    config = car::RouterConfig::LoadFromFile(args["config"].as<std::string>());
  } catch (const std::exception& e) {
    std::cerr << "failed to load config: " << e.what() << "\n";
    return 1;
  }

  car::ReplicaPool pool(config.replicas);
  car::PrefixTrie trie(config.cache_ttl);
  car::RoutingPolicy routing(trie, pool, config.cache_aware);
  car::WordHashTokenizer tokenizer;

  boost::asio::io_context ioc{config.worker_threads};

  boost::asio::signal_set signals(ioc, SIGINT, SIGTERM);
  signals.async_wait([&](auto, auto) { ioc.stop(); });

  car::OpenAiProxyServer server(ioc, config, pool, routing, tokenizer);
  server.Run();

  std::vector<std::thread> threads;
  for (int i = 1; i < config.worker_threads; ++i) {
    threads.emplace_back([&ioc] { ioc.run(); });
  }
  ioc.run();
  for (auto& t : threads) t.join();

  return 0;
}
