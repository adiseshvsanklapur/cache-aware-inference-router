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
  trie so the *next* turn in a conversation routes correctly too. Every
  response carries `X-Car-Cache: hit|miss` and `X-Car-Route-Us` (routing
  decision time in microseconds, excluding upstream generation), and
  `GET /metrics` exposes the same as Prometheus counters/gauges.
- **Baseline mode** (`cache_aware: false` in router config): routes with
  plain round robin instead of the prefix trie, so the same router binary
  can be pointed at the same replica fleet to measure the latency delta
  cache-aware routing actually provides.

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
deploy/docker/       Dockerfiles + compose for both mock (CPU) and real
                      vLLM (GPU) multi-replica stacks
deploy/k8s/          Deployment/StatefulSet/Service manifests for a real
                      GPU-backed vLLM fleet + the router in front of it
deploy/config.*.json Router configs for each target (mock, real vLLM
                      cache-aware, real vLLM baseline round-robin)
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
model, so it can't validate output correctness or produce real latency
numbers. This requires an NVIDIA GPU, which this dev environment does not
have; run this section on a rented GPU box (e.g. a single-GPU instance is
enough for a small model).

**1. Bring up a real 3-replica vLLM fleet:**

```sh
VLLM_MODEL=Qwen/Qwen2.5-1.5B-Instruct \
docker compose -f deploy/docker/docker-compose.vllm.yml up --build
```

This also builds and starts the router against
`deploy/config.vllm-local.json` (cache-aware mode), listening on `:8080`.
Wait for all three `vllm-replica-*` containers to report healthy
(`--enable-prefix-caching` is on by default in the compose command) before
sending traffic — first boot downloads model weights and can take a few
minutes.

**2. Generate a realistic prompt corpus** (shared system prompts,
few-shot templates, and multi-turn conversations with growing shared
prefixes — the traffic shape prefix caching actually targets):

```sh
python3 tools/verify/gen_prompts.py --count 2000 --out prompts.txt
```

**3. Run the verification harness** against the router and, separately,
straight to one vLLM replica with `temperature=0`:

```sh
./build/tools/verify/car_verify \
  --router-host 127.0.0.1 --router-port 8080 \
  --direct-host 127.0.0.1 --direct-port 9000 \
  --model Qwen/Qwen2.5-1.5B-Instruct \
  --prompts prompts.txt --count 50000 --max-tokens 32
```

This fails (exit code 2) on any token-level divergence between router and
direct-engine output, and prints p50/p99 latency, cache hit rate, and
routing-decision-only overhead (from the `X-Car-Route-Us` response
header — isolated from upstream generation time, which is what the
"router overhead" claim is actually about). Re-run mid-pass with `docker
compose kill vllm-replica-1` (or similar) to exercise the replica-failure
path — the router should fail over to the other two replicas with zero
divergence.

**4. Get the p99 delta this router buys** by starting a second router
instance against the same fleet with `deploy/config.vllm-baseline.json`
(`cache_aware: false`, plain round robin), running the harness against it
too, and diffing the two `router p99` numbers.

## Status

Core routing logic (trie, policy, replica pool), the OpenAI-compatible
proxy, and the verification harness are implemented and unit-tested (see
`ctest --test-dir build`). A cache-aware/baseline toggle
(`cache_aware` in router config) and routing-only latency instrumentation
(`X-Car-Route-Us` header, `car_routing_us_*` metrics) exist specifically
to produce defensible p99-delta and overhead numbers from a real run.

**Not yet done: an actual run against live vLLM replicas.** Everything
above builds, passes its unit tests, and has been smoke-tested against the
mock replica, but the latency/hit-rate/verification numbers this project
is meant to report have not yet been measured on real hardware — that's
the next and last step. See `deploy/docker/docker-compose.vllm.yml` and
`deploy/k8s/vllm-statefulset.yaml` for the target deployment shape.

Connection pooling, streaming responses, and a real BPE tokenizer
(currently a word-hash stand-in used only for prefix-matching, not
decoding) are open follow-ups beyond the initial verification pass.

## License

MIT
