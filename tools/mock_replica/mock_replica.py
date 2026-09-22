#!/usr/bin/env python3
"""Mock vLLM replica: implements enough of the OpenAI-compatible API
(/v1/completions, /v1/chat/completions) to drive the router's dev
loop without a GPU. Simulates prefix-cache behavior by tracking which
prompt prefixes it has "seen" and shortening simulated latency (as a
stand-in for skipped prefill) on repeat prefixes, so the router's
p99/hit-rate numbers are directly observable end-to-end before the
real-vLLM verification pass.
"""
import argparse
import asyncio
import hashlib
import random
import time
import uuid

from fastapi import FastAPI, Request
from fastapi.responses import JSONResponse
import uvicorn

app = FastAPI()

# Replica identity + simulated cache state, set from CLI args at startup.
REPLICA_ID = "unset"
COLD_PREFILL_MS_PER_TOKEN = 8.0
CACHED_PREFILL_MS_PER_TOKEN = 0.5
DECODE_MS_PER_TOKEN = 12.0
seen_prefixes: set[str] = set()


def prefix_key(text: str, n_words: int = 8) -> str:
    words = text.split()[:n_words]
    return hashlib.sha1(" ".join(words).encode()).hexdigest()


def fake_completion_text(n_tokens: int) -> str:
    words = ["lorem", "ipsum", "dolor", "sit", "amet", "consectetur"]
    return " ".join(random.choice(words) for _ in range(n_tokens))


async def simulate_latency(prompt: str, max_tokens: int) -> bool:
    key = prefix_key(prompt)
    cache_hit = key in seen_prefixes
    seen_prefixes.add(key)

    prompt_tokens = max(1, len(prompt.split()))
    per_token = CACHED_PREFILL_MS_PER_TOKEN if cache_hit else COLD_PREFILL_MS_PER_TOKEN
    prefill_ms = prompt_tokens * per_token
    decode_ms = max_tokens * DECODE_MS_PER_TOKEN
    await asyncio.sleep((prefill_ms + decode_ms) / 1000.0)
    return cache_hit


@app.get("/healthz")
async def healthz():
    return {"status": "ok", "replica_id": REPLICA_ID}


@app.post("/v1/completions")
async def completions(request: Request):
    body = await request.json()
    prompt = body.get("prompt", "")
    max_tokens = int(body.get("max_tokens", 16))

    cache_hit = await simulate_latency(prompt, max_tokens)
    text = fake_completion_text(max_tokens)

    return JSONResponse({
        "id": f"cmpl-{uuid.uuid4().hex[:12]}",
        "object": "text_completion",
        "created": int(time.time()),
        "model": body.get("model", "mock-model"),
        "replica_id": REPLICA_ID,
        "cache_hit": cache_hit,
        "choices": [{
            "text": text,
            "index": 0,
            "logprobs": None,
            "finish_reason": "length",
        }],
        "usage": {
            "prompt_tokens": len(prompt.split()),
            "completion_tokens": max_tokens,
            "total_tokens": len(prompt.split()) + max_tokens,
        },
    })


@app.post("/v1/chat/completions")
async def chat_completions(request: Request):
    body = await request.json()
    messages = body.get("messages", [])
    prompt = "\n".join(m.get("content", "") for m in messages)
    max_tokens = int(body.get("max_tokens", 16))

    cache_hit = await simulate_latency(prompt, max_tokens)
    text = fake_completion_text(max_tokens)

    return JSONResponse({
        "id": f"chatcmpl-{uuid.uuid4().hex[:12]}",
        "object": "chat.completion",
        "created": int(time.time()),
        "model": body.get("model", "mock-model"),
        "replica_id": REPLICA_ID,
        "cache_hit": cache_hit,
        "choices": [{
            "index": 0,
            "message": {"role": "assistant", "content": text},
            "finish_reason": "stop",
        }],
        "usage": {
            "prompt_tokens": len(prompt.split()),
            "completion_tokens": max_tokens,
            "total_tokens": len(prompt.split()) + max_tokens,
        },
    })


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", type=int, default=9000)
    parser.add_argument("--replica-id", default=None)
    args = parser.parse_args()

    REPLICA_ID = args.replica_id or str(args.port)
    uvicorn.run(app, host="0.0.0.0", port=args.port, log_level="warning")
