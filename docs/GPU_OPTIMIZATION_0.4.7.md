# PrimMiner 0.4.7-alpha — GPU diagnostic optimization

## Physical 0.4.6 baseline

Operator-provided results, December 18, 2026; NVIDIA GeForce GTX 1080 Ti,
driver 560.94, 28 reported compute units and 11,263 MiB reported memory.
No live jobs, network mining or rewards were involved.

| Result | Low | Medium | High |
|---|---:|---:|---:|
| Nominal batch size | 128 | 256 | 512 |
| Host pause (ms) | 10 | 5 | 0 |
| Verified self-check digests | 68 | 68 | 68 |
| Verified monitored digests | 39,168 | 80,896 | 830,464 |
| Measured elapsed (s; rounded) | 5.00 | 5.01 | 5.01 |
| Verified end-to-end (H/s) | 7,828.65 | 16,155.39 | 165,854.09 |
| Starting temperature (C) | 29 | 31 | 31 |
| Ending/peak sampled temperature (C) | 33 | 35 | 36 |
| Peak sampled board power (W) | 57.6 | 57.8 | 57.9 |
| Reported fan (%) | 23 | 23 | 23 |

All 950,528 monitored and 204 self-check digests reportedly matched the CPU
reference. Total: 950,732. These short controlled samples are not sustained
mining hashrates or proof of maximum device capability. Sensor readings are
device-wide samples, not per-process measurements. Thermal cutoff activation
has not been demonstrated on physical hardware.

## 0.4.7 implementation

- Preserve the 68-digest reference and fixed 4,096-digest benchmark.
- Allocate the immutable synthetic work buffer, device output buffer and
  host readback buffer once for the monitored test. Change only the starting
  nonce per dispatch; read and compare every active 32-byte digest on the
  CPU. This removes repeated allocations and repeated input initialization,
  not the required digest readbacks.
- Low and Medium keep the prior 128/256-item dispatches and 10/5 ms pauses.
  High starts at 512 items; it doubles up to 4,096 after a dispatch/read below
  20 ms, halves toward 512 after a dispatch/read above 50 ms, and otherwise
  retains the size. Clamp the last dispatch to remaining hash budget.
  These are conservative scheduling heuristics, not utilization targets
  or guarantees about dispatch latency.
- Report persistent buffer setup (outside measured loop), completed batches,
  largest batch, stop reason, cumulative host dispatch + blocking read
  time, CPU reference verification time, other loop time, and full-loop
  verified rate. Individual phase rates exclude the other phases. Dispatch
  + read is host elapsed time, not device kernel-only time.
- Explicit opt-in, exact NVIDIA temperature identity match, 75 C cutoff,
  fail-closed sensors, before/after batch checks plus check immediately
  after readback, 1–10 measured seconds and 1,048,576 monitored-digest cap.
  No overlapping queued work or auto retry. An in-flight driver call,
  verification, setup and cleanup can extend wall time; GUI helper watchdog
  and cancel requests remain. No thermal cutoff is a hardware safety
  guarantee. No changes to fan speed, clocks or power settings.
- Report only successful fully verified batches; full results rejected on
  error, missed temperature guard or mismatch. GUI presents the final
  summary above sample logs.

## Tests and next measurement

Local deterministic tests check adaptive scheduling limits, partial batches and
latency response. Linux native CPU OpenCL runtime fixture checks exactly
5 persistent dispatches (512 + 1024 + 2048 + 4096 + 127 = 7,807 digests),
including reused buffers and a non-power-of-two final dispatch. No CI mining
or actual GPU workload. GPU performance, telemetry and charts must be checked
on real supported hardware before any performance claims.

For a physical comparison: in Hardware, discover the device, select it,
choose 5 seconds and Low initially, then rediscover and repeat at Medium and
High. Note if the cap ends the test early. Capture the final summary and
the sensor measurements. Compare the full verified rate with the 0.4.6
baseline, and use separate timings to identify the dominant bottleneck.
