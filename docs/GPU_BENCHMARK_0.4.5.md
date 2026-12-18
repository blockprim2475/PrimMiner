# PrimMiner 0.4.5-alpha — first verified offline GPU benchmark

## Physical device milestone (user-reported)

On December 17, 2026 the operator ran the verified Windows 0.4.4-alpha
portable binary on an NVIDIA GeForce GTX 1080 Ti. The 0.4.3 Hardware
page showed NVIDIA driver 560.94, 11263 MiB reported OpenCL global
memory, 28 compute units and 40 logical CPU workers. The subsequent
explicit 0.4.4 self-check produced this operator-provided output:

```text
Offline GPU self-check (entry 1): NVIDIA GeForce GTX 1080 Ti
All fixed fixture digests matched CPU reference. No network or mining rewards.
Verified digests: 68
```

This is reported physical-device evidence for the fixed prepared-share
digest kernel, not an independently observed benchmark, long-running
stability result, or pool acceptance result. It does not establish support
for all NVIDIA, AMD, Intel, Metal or other GPU devices.

## New benchmark and presentation

In Hardware, explicitly discover local GPUs, select one driver entry,
and click Run GPU benchmark. Confirmation is required. The helper
re-enumerates local devices and recompiles the same embedded kernel.
It first checks the same 68 fixed fixture digests (mandatory). Only if
all pass, it dispatches eight disjoint 512-digest synthetic batches,
4,096 total. Each output digest is compared with the CPU reference;
a mismatch, driver failure, or incomplete output rejects the result.
No pool, wallet or arbitrary job work is accepted by this path. No
automatic start or repeated workload. Selecting an entry does not imply
unique physical identity; OpenCL driver entries can duplicate devices.

Two distinct measurements are reported:

- Batch dispatch + read rate: number of verified benchmark digests divided
  by cumulative host-measured queue dispatch and blocking read time.
- Verified end-to-end rate: number of verified benchmark digests divided
  by total wall time for the benchmark phase, including allocation,
  argument setup, dispatch, read and CPU verification.

Neither includes initial driver enumeration, context creation, compilation
or the 68-digest self-check. Neither is a sustained pool mining rate;
the tiny workload emphasizes dispatch and verification overhead.
No rate is shown for failed or incomplete verification. The helper
checks a ten-second benchmark-phase deadline between batches; a
running driver call may block beyond that. The GUI enforces a
30-second process timeout, provides Cancel, and requires rediscovery
before a repeat. CPU tests and pool diagnostics are mutually excluded
with GUI GPU benchmarking. Thermal, fan and power controls are not
implemented; no sustained or multi-device GPU work is enabled.

Developer CLI equivalent (after a fresh complete inventory):
```powershell
.\primminer-cli.exe gpu-benchmark 1
```
The CLI diagnostic has fixed digest bounds but an external supervisor
is necessary for a stuck driver call. Windows CI checks the kernel and
GUI inventory parsing/control state with no actual GPU workload.
Linux CPU OpenCL runtime CI compiles the exact kernel and checks both
the 68-digest self-check and all 4,096 benchmark digests. This is not
physical GPU benchmarking evidence.

## Next verification

Capture a real physical-device 0.4.5 benchmark result, including both
rates and the 4,096 verified digests. Validate on other actual GPU
models before attempting long workloads. Dev-provided ZEEV testnet
node/wallet and the operator-confirmed live pool share remain separate
gates. PrimMiner Fleet is an independent, planned commercial product.
