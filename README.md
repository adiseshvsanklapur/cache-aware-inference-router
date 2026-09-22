# Cache-Aware Inference Router for vLLM Fleets

A C++20 reverse proxy that sits in front of a fleet of vLLM replicas and
routes each incoming request to the replica most likely to already hold
its prompt prefix in KV cache — instead of round-robin or random load
balancing, which scatters repeat prefixes across replicas and forces
redundant prefill work.

Speaks the OpenAI-compatible API (`/v1/completions`, `/v1/chat/completions`),
so it's a drop-in in front of any OpenAI-API-compatible engine, vLLM included.

## Why

vLLM's automatic prefix caching (APC) only helps if repeat requests land on
the *same* replica. A naive load balancer defeats this by spreading
identical or overlapping prompts (shared system prompts, few-shot
templates, multi-turn conversations) across the fleet. This router keeps a
lightweight shadow of "which replica last served which prefix" and uses
longest-prefix-match to pin follow-up requests to the replica that's
actually warm for them, falling back to least-loaded when there's no
useful match.

## How it works

- **Prefix trie** (`include/car/prefix_trie.hpp`): a thread-safe trie over
  token sequences. Each node records which replica last completed a
  request covering that prefix, with a TTL so stale entries (evicted KV
  blocks) age out.
- **Routing policy** (`include/car/routing_policy.hpp`): longest-prefix-match
  against the trie; a match shorter than `kMinPrefixMatchTokens` is treated
  as noise (e.g. shared punctuation) and falls back to least-loaded.
- **Proxy server** (`include/car/openai_proxy.hpp`): async Boost.Beast HTTP
  server. Parses the prompt out of the request body, routes, forwards to
  the chosen replica, and records the full prompt+completion back into the
  trie so the *next* turn in a conversation routes correctly too.

This is a router-side heuristic, not a query into vLLM's real cache
state — it infers affinity from routing history rather than patching vLLM
to expose ground-truth cache block ownership. That keeps the router fully
decoupled from the engine and deployable in front of any
OpenAI-API-compatible backend.

## Repo layout

```
include/car/        Public headers (core logic, no I/O in prefix_trie/routing_policy)
src/                 Implementation, including the Boost.Asio/Beast server
test/                Catch2 unit tests for trie, routing policy, replica pool
tools/mock_replica/  FastAPI stand-in for vLLM — same API shape, simulated
                      cache-hit latency, for GPU-free local iteration
tools/verify/        C++ harness: replays prompts through router vs. direct
                      engine, diffs completions token-for-token, reports
                      p50/p99 latency
deploy/docker/       Dockerfiles + compose for local multi-replica dev
deploy/k8s/          Deployment/Service manifests for a real vLLM fleet
```

## Building

Requires CMake 3.24+, a C++20 compiler, Boost 1.81+, and OpenSSL.

```sh
cmake -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j
ctest --test-dir build --output-on-failure
```

## Running locally against mock replicas

No GPU required — the mock replica mimics vLLM's API shape and simulates
prefill savings on a cache hit so you can see the routing behavior and
metrics end-to-end.

```sh
# start 3 mock replicas
docker compose -f deploy/docker/docker-compose.mock.yml up --build

# in another terminal, run the router
./build/car_router --config deploy/config.mock.json

# send a request
curl -s localhost:8080/v1/completions \
  -d '{"model":"mock","prompt":"You are a helpful assistant. Explain TCP.","max_tokens":16}' | jq

# check routing/cache metrics
curl -s localhost:8080/metrics
```

## Verifying against real vLLM

The mock replica is for fast local iteration only — it does not run a real
model, so it can't validate output correctness. The numbers in this
project's writeup (latency, cache hit rate, output equivalence) come from
running the verification harness against actual vLLM replicas:

```sh
python3 tools/verify/gen_prompts.py --count 500 --out prompts.txt

./build/tools/verify/car_verify \
  --router-host 127.0.0.1 --router-port 8080 \
  --direct-host 127.0.0.1 --direct-port 9000 \
  --prompts prompts.txt --count 50000 --max-tokens 32
```

This sends every prompt through the router and, separately, straight to a
fixed vLLM replica with `temperature=0`, and fails (exit code 2) on any
token-level divergence between the two paths.

## Status

Early scaffold: core routing logic (trie, policy, replica pool) is
implemented and unit-tested; the HTTP proxy and verification harness are
implemented but not yet run against a live vLLM fleet. See `deploy/k8s/`
for the target deployment shape. Connection pooling, streaming responses,
and a real BPE tokenizer (currently a word-hash stand-in used only for
prefix-matching, not decoding) are open follow-ups.

## License

MIT
