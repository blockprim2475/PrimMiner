# PrimMiner 0.4.9-alpha — extended offline GPU diagnostics

## Physical 0.4.8 baseline (operator-reported, December 18, 2026)

NVIDIA GeForce GTX 1080 Ti, driver 560.94, Windows, 40 logical CPU workers
previously reported. All three tests selected High intensity and 5 seconds;
the 1,048,576-digest cap ended each early.

| Result | 1 worker | 2 workers | 4 workers |
|---|---:|---:|---:|
| Monitored verified digests | 1,048,576 | 1,048,576 | 1,048,576 |
| Verified elapsed (s) | 4.23 | 3.03 | 1.24 |
| Verified full-loop H/s | 247,731.67 | 346,499.70 | 846,114.30 |
| CPU verification (s) | 4.082696 | 2.852134 | 1.103410 |
| Dispatch/read (s) | 0.069782 | 0.103919 | 0.099060 |
| Other measured loop (s) | 0.080230 | 0.070143 | 0.036814 |
| CPU verification H/s | 256,834.21 | 367,646.12 | 950,304.79 |
| Host dispatch/read H/s | 15,026,389.21 | 10,090,349.48 | 10,585,240.09 |
| Peak sampled GPU temperature (C) | 31 | 31 | 32 |
| Peak sampled GPU board power (W) | 57.5 | 57.4 | 57.5 |

All 3,145,728 monitored and 204 fixed preflight digests reportedly matched.
Four workers delivered 3.42x the single-worker measured rate, and 3.49x
the 0.4.7 High baseline. CPU comparison occupied about 89% of the measured
four-worker loop. The single two-worker result is not a reliable scaling
curve; the unexpectedly large two-to-four jump needs repeated controlled
samples. Temperature, power and utilization are coarse sampled GPU
telemetry, not total-system power or CPU thermal evidence. These measurements
do not establish sustained mining hashrate or ASIC/protocol compatibility.

## Design

- Requested CPU verification workers: 1 (default), 2, 4, 8. Effective
  count remains capped by reported logical processors. Eight-worker mode
  is opt-in and retains immutable work/readback, partitioned independent
  CPU reference comparison, reusable threads and a full batch barrier.
- Explicit **Hash cap**: Standard 1,048,576 (default, comparable to 0.4.8)
  or Extended 4,194,304. Only these two budgets are accepted by core/CLI.
  Duration remains 1–10 measured seconds. The loop stops scheduling batches
  when duration or the selected hash cap is reached, whichever occurs first.
  The final batch may extend beyond the requested wall-clock time; the cap
  is never exceeded. Preflight, setup and helper startup are outside the
  measured loop. No increase to 4096 maximum batch size or GUI watchdog.
- Existing exact NVIDIA identity, 68-digest preflight, 75 C GPU temperature
  guard before dispatch, after readback and after CPU comparison, explicit
  cancel and no-network behavior are preserved. CPU temperature monitoring
  is not implemented; do not claim the GPU cutoff protects the CPU. Further
  workload expansion requires reliable per-platform CPU thermal evidence.
- Summary reports configured cap, requested duration, requested/effective
  workers, actual verified count, stop reason and per-phase rates.
- No sustained mining, wallet operations, remote device management, clock,
  power or fan changes. No changes to the algorithm or kernel.

## Validation plan

Host fixtures exercise 1/2/4/8 requested workers, including small uneven
partitions, corruption at first/middle/last positions, pool reuse,
invalid inputs and nonce wrap guards. Budget fixtures prove both approved
caps, reject arbitrary caps before driver access and simulate bounded
batch accounting. The CPU OpenCL fixture executes the same fixed 7807
digests for each requested worker count. Native Windows packaging and
offscreen GUI smoke check the defaults and options; physical extended
diagnostics still require testing.

On the same physical card and host, choose High intensity, 5 seconds,
Standard cap, then compare 4 and 8 workers. Rediscover before each test.
Repeat comparable samples if the host is stable; do not assume linear
scaling. Only after Standard passes, try Extended with four workers, then
eight if stable. Record every summary and sampled temperatures, stop
reason and effective workers. Allow the host to cool between runs.
Stop if the host becomes unusually hot, unstable or unresponsive; CPU
temperature is not monitored by PrimMiner. No higher duration is enabled.

## Local development checks (source, December 18, 2026)

Compiled the reference core with GCC 14.2 and system OpenSSL. Passed the
offline PoW reference checks, CPU counter/local GPU inventory fixtures,
680 CPU-shim kernel comparisons, telemetry/thermal and adaptive budget
fixtures, requested/effective 1/2/4/8 worker comparator fixtures,
11 CLI invalid-argument cases, seven Stratum loopback tests and ten
pilot-readiness tests. No OpenCL CPU runtime, physical GPU, Qt desktop or
native Windows/macOS binary was tested in this local build environment.
Native CI must verify those platform-specific build and package paths.
