# PrimMiner 0.4.6-alpha — monitored offline diagnostics

## Physical GPU result from 0.4.5-alpha

Operator-provided output, December 17, 2026 (not reproduced in CI):

| NVIDIA GeForce GTX 1080 Ti | Result |
|---|---:|
| Fixed self-check digests verified | 68 |
| Benchmark digests verified | 4,096 |
| Total compared with CPU reference | 4,164 |
| Dispatch + read seconds | 0.005971 |
| Verified benchmark elapsed seconds | 0.025144 |
| Batch dispatch + read rate | 686,028.20 H/s |
| Verified end-to-end rate | 162,901.69 H/s |

The rates describe a very short offline synthetic sample, not sustained mining performance.

## New in 0.4.6

- Click **Hardware → Discover local GPUs**, choose an entry, then **Read GPU sensors**.
- NVIDIA NVML read-only telemetry: GPU temperature, GPU utilization, memory utilization, reported fan percentage, and board power. Each sensor may be individually unavailable. Fan is a driver-reported percentage of rated speed, not RPM; utilization is device-wide, not exclusively PrimMiner.
- Bind the selected OpenCL device to NVML using its exposed PCI bus identity (KHR PCI extension) and/or UUID (KHR device UUID extension). Never match on device name, memory size or list order. If both resolved handles disagree, fail closed. Windows loads NVML from System32 or the standard NVIDIA Program Files path, Linux loads the installed versioned library. macOS and non-NVIDIA telemetry are not implemented; the short existing benchmark remains available on supported OpenCL devices.
- Choose 1–10 seconds (default 5), low/medium/high (128/256/512 items per dispatch plus 10/5/0 ms host pause); **Run monitored test**, confirm explicitly. Every digest is verified on the host after each dispatch, starting with the fixed 68-digest fixture. Maximum 1,048,576 monitored digests, with no repeated tests or network activity. Intensity is a workload scheduling setting, not a guaranteed GPU utilization percentage.
- Show live verified-rate and temperature samples and two measured-history charts while the helper runs; the result is only accepted if all digests and temperature checks succeed. The existing fixed 4,096-digest benchmark is unchanged and does **not** have this guard.
- No concurrent PrimMiner CPU test or pool pilot; cancel from Hardware. Parent helper watchdog is 45 seconds including compilation. The 1–10 seconds applies to the measured loop only; compilation, self-check, an in-flight driver call, verification and cleanup can extend total run time. Temperature data is checked before and after each batch and before dispatch. At 75 C or missing/invalid temperature data, stop scheduling GPU work and reject the result. There is no guarantee of immediate interruption inside a driver call, and the cutoff is not a hardware safety guarantee. No fan/clock/power settings altered.

CLI: `primminer-cli gpu-telemetry 1` and `primminer-cli gpu-monitored-test 1 5 1`.

## Validation gates

Unit fixtures cover identity formatting, unsupported/missing sensor behavior, cutoff boundaries, and CLI bounds. The existing CPU OpenCL runtime synthetic fixture remains in Linux CI. No hosted runner attempts live mining or GPU load tests. Physical NVML binding, individual sensors, and real monitored loop performance must be verified by the operator on a compatible GPU. No node, wallet, live GPU pool support, sustained mining, rewards or fleet management is included.
