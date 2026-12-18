# PrimMiner 0.4.8-alpha — parallel CPU verification

## Physical 0.4.7 baseline (operator-reported)

December 18, 2026, NVIDIA GeForce GTX 1080 Ti, driver 560.94.
These are bounded, offline measurements, not a live mining rate.

| Measurement | Low | Medium | High |
|---|---:|---:|---:|
| Verified monitored digests | 40,192 | 81,664 | 1,048,576 |
| Verified H/s | 8,011.41 | 16,294.88 | 242,637.42 |
| Dispatch + read H/s | 268,212.38 | 744,403.12 | 13,137,333.76 |
| CPU verification H/s | 129,971.93 | 120,668.77 | 252,686.03 |
| Peak sampled temperature (C) | 34 | 36 | 36 |
| Peak sampled board power (W) | 57.9 | 58.0 | 58.4 |

High reached the 1,048,576-digest cap in 4.32 s, with 4.149719 s in CPU
verification, 0.079816 s in dispatch/read, and 0.092040 s in other loop time.
The 13.14 MH/s figure is host dispatch+read phase throughput only, not sustained
mining performance. Full verified rate improved 46.3% from 0.4.6 High.
All 1,170,432 monitored and 204 self-check digests reportedly matched.
Across 0.4.6 and 0.4.7, 2,121,368 digest comparisons reportedly passed.

## Changes

- Explicit **CPU verification workers** selection: 1 (default), 2 or 4.
  Actual count is capped at the OS-reported logical processor count.
  Start at one worker; CPU temperature monitoring is unavailable.
- One worker retains the serial reference verification path. More workers
  use persistent threads, one immutable work buffer and readback span,
  disjoint contiguous partitions and a barrier per batch. Each thread uses
  the same independent reference hash function with its own local state.
- A batch is accepted only after all partitions succeed and thermal checks
  pass. Mismatch, worker exception, invalid count or nonce overflow rejects
  the batch; no partial success, automatic retry or skipped comparisons.
- No additional queued GPU work while CPU verification is in progress.
  The 68 fixed self-check digests still use the serial reference.
  Buffer and worker setup are measured separately, outside the diagnostic loop.
- Same fixed 1,048,576-hash budget, 1–10 measured seconds, 128/256 or adaptive
  512–4096 batch sizes, device identity gate, 75 C GPU cutoff, cancel and
  helper watchdog. GPU temperature is checked after readback and after
  verification; an in-flight call or bounded CPU verification can extend
  wall duration. The software cutoff is not a hardware safety guarantee.
  No live pool mining, network action, clock, fan or power modification.
- Start with one worker and High intensity after device rediscovery to establish
  the version-matched baseline. Compare 2 and 4 workers individually for the
  same 5-second duration; the fixed cap may complete early. Do not expect
  linear scaling; worker synchronization and CPU runtime overhead matter.

## Validation

Deterministic CPU comparator fixtures exercise one, two and four requested
workers, reusable pools, uneven/very small batches, maximum 4096-size batch,
nonces near uint32 maximum, first/middle/last digest corruption, invalid
lengths, invalid workers and wraparound. Native CPU OpenCL correctness fixture
uses the fixed 7807-digest sequence for each requested worker count with
the same persistent buffer path; no hosted GPU or network mining tests.
Physical measurement remains necessary.

## Device coverage

The application still identifies the selected OpenCL device and requires a
fresh mandatory serial 68-digest preflight for every explicit diagnostic.
Monitored tests must also bind the exact selected device to valid NVIDIA
telemetry; missing or invalid temperature prevents work. A passing diagnostic
is evidence for the tested hardware/driver, not certification of an entire
GPU family or live pool support. Non-NVIDIA telemetry, live GPU mining and
ASIC integrations remain separate development milestones.
