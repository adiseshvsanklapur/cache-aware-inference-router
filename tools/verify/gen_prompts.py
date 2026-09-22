#!/usr/bin/env python3
"""Generates a prompt file for the verification harness.

Two traffic shapes, mixed by --conversation-ratio:

  - Multi-turn conversations: a shared system prompt/persona followed by
    a growing transcript (turn N's prompt is turn N-1's prompt + a new
    question), mimicking a chat UI. This is the traffic shape prefix
    caching actually targets, since every turn after the first shares
    an ever-longer prefix with the one before it.
  - Single-shot prompts with a shared system-prefix (or fully unique),
    for single-turn cache-hit and cache-miss coverage.

The verification harness samples lines from this file with replacement,
so a modest --count here (a few hundred to a few thousand distinct
prompts) is enough to drive tens of thousands of generations with a
realistic mix of cache hits and misses.
"""
import argparse
import random

SYSTEM_PREFIXES = [
    "You are a helpful assistant. Answer concisely.",
    "You are an expert Python developer. Review the following code.",
    "You are a customer support agent for a SaaS product.",
    "You are a patient math tutor working with a high school student.",
    "You are a terse senior SRE debugging a production incident.",
]

TOPICS = [
    "database indexing", "kubernetes networking", "rust ownership",
    "gradient descent", "binary search trees", "tcp congestion control",
    "cache eviction policies", "distributed consensus", "regex engines",
    "garbage collection", "load balancing algorithms", "b-tree splits",
    "quorum reads", "websocket backpressure", "memory fragmentation",
]

FOLLOW_UPS = [
    "Can you give a concrete example?",
    "What are the tradeoffs versus the alternative approach?",
    "How does this behave under high concurrency?",
    "What would break this in production?",
    "Summarize that in one sentence.",
]


def gen_conversation(rng: random.Random, topic: str) -> list[str]:
    """Returns each turn's *cumulative* prompt (prefix of the next)."""
    prefix = rng.choice(SYSTEM_PREFIXES)
    turns = [f"{prefix} Explain {topic}."]
    n_follow_ups = rng.randint(1, len(FOLLOW_UPS))
    for follow_up in rng.sample(FOLLOW_UPS, n_follow_ups):
        prior = turns[-1]
        turns.append(f"{prior}\n\n{follow_up}")
    return turns


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--count", type=int, default=500,
                         help="number of distinct single-shot prompts / conversations to seed")
    parser.add_argument("--shared-prefix-ratio", type=float, default=0.6,
                         help="fraction of single-shot prompts that share a system prefix")
    parser.add_argument("--conversation-ratio", type=float, default=0.5,
                         help="fraction of --count that are expanded into multi-turn conversations")
    parser.add_argument("--out", default="prompts.txt")
    parser.add_argument("--seed", type=int, default=7)
    args = parser.parse_args()

    rng = random.Random(args.seed)
    lines: list[str] = []
    for i in range(args.count):
        topic = rng.choice(TOPICS)
        if rng.random() < args.conversation_ratio:
            lines.extend(gen_conversation(rng, topic))
        elif rng.random() < args.shared_prefix_ratio:
            prefix = rng.choice(SYSTEM_PREFIXES)
            lines.append(f"{prefix} Explain {topic} in two sentences.")
        else:
            lines.append(f"Unique prompt {i}: describe {topic} for a beginner.")

    with open(args.out, "w") as f:
        f.write("\n".join(lines) + "\n")
    print(f"wrote {len(lines)} prompts to {args.out} "
          f"(seeded from {args.count} conversations/prompts)")


if __name__ == "__main__":
    main()
