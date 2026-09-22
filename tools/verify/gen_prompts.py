#!/usr/bin/env python3
"""Generates a prompt file for the verification harness. A chunk of
prompts intentionally share prefixes (simulating repeat system
prompts / few-shot templates) so the cache-hit path actually gets
exercised, alongside fully unique prompts for cache-miss coverage.
"""
import argparse
import random

SYSTEM_PREFIXES = [
    "You are a helpful assistant. Answer concisely.",
    "You are an expert Python developer. Review the following code.",
    "You are a customer support agent for a SaaS product.",
]

TOPICS = [
    "database indexing", "kubernetes networking", "rust ownership",
    "gradient descent", "binary search trees", "tcp congestion control",
    "cache eviction policies", "distributed consensus", "regex engines",
    "garbage collection",
]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--count", type=int, default=200)
    parser.add_argument("--shared-prefix-ratio", type=float, default=0.6)
    parser.add_argument("--out", default="prompts.txt")
    args = parser.parse_args()

    rng = random.Random(7)
    lines = []
    for i in range(args.count):
        topic = rng.choice(TOPICS)
        if rng.random() < args.shared_prefix_ratio:
            prefix = rng.choice(SYSTEM_PREFIXES)
            lines.append(f"{prefix} Explain {topic} in two sentences.")
        else:
            lines.append(f"Unique prompt {i}: describe {topic} for a beginner.")

    with open(args.out, "w") as f:
        f.write("\n".join(lines) + "\n")
    print(f"wrote {len(lines)} prompts to {args.out}")


if __name__ == "__main__":
    main()
