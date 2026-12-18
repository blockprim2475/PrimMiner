# Parallel CPU reference engine — offline experimental branch

Base: validated 0.4.1-alpha testnet pilot (9e60fcf4e5890cd0cfa64fdf570c76b482fd71c2).
The packaged app and network pilot are unchanged. The new development-only CLI
command is an offline reference calculation, not a miner and not a share submission.

```
primminer-cli scan-node-parallel HEADER_HEX TARGET_HEX LIMIT START WORKERS
```

- Range limit 1..50,000, explicit start nonce; 32-bit wrap rejected.
- Requested workers 1..32, capped at detected hardware concurrency and range size.
- Each worker owns its hash buffer and a disjoint contiguous interval.
- All assigned nonces are evaluated exactly once. The smallest qualifying nonce
  is chosen deterministically after workers join; attempted equals range length.
- Worker failures propagate and no partial-range result is emitted.
- Timings include thread creation and joining; no speedup claim is made.
- Gated offline tests compare candidate and digest to the independent Python
  reference, check full range accounting, zero/max boundaries, worker bounds and
  unchanged serial pilot behavior.

This primitive is not connected to network mining in 0.4.1. Before integrating
with continuous mining, add cancellable sustained workers, monotonic job/target
generation checks, stale-share rejection, bounded resource usage and truthful
telemetry; verify the actual ZEEV pool with a controlled authorized share first.
No change is made to public endpoint authentication, Heritage pricing, or app UI.
