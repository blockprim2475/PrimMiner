# PrimMiner 0.4.4-alpha — first GPU reference diagnostic

This is a standalone desktop developer milestone, not PrimMiner Fleet, a real
GPU miner, or a proof of public-chain acceptance. The GPU diagnostic is not
run at application startup, from any pool, or by the desktop Start CPU test.

## Kernel and validation

The OpenCL C 1.2 kernel in `src/core/kernels/share_hash.cl` implements the
prepared-share digest used by the existing independently tested CPU reference.
It takes synthetic prepared bytes and a bounded starting nonce, produces one
32-byte raw digest per work-item, and does not choose targets or submit shares.
It explicitly serializes little-endian words and handles the full-rate
SHA3-256 input with a separate padding block. No optimization claims.

CMake embeds the exact reviewed source into the CLI; the application does not
load replacement kernels from writable external files. A C++ address-space
shim executes the exact source against the CPU reference for 680 distinct
fixture/header/nonce combinations, including nonzero start and UINT32_MAX.
That shim tests arithmetic and output, not OpenCL compilation, device execution,
or throughput. A second optional CTest uses an actual CPU OpenCL driver to
compile and execute the fixed OpenCL fixture and verify every returned digest.
It must pass with the designated runtime installed; hardware absence is not
counted as a success. A CPU runtime pass is not physical GPU validation.

## Explicit, local developer test

Inspect the current local driver entries with `primminer-cli gpu-inventory`.
Only after confirming an entry and stable inventory, a developer on an
authorized computer may invoke `primminer-cli gpu-selfcheck 1` where 1 is
the one-based OpenCL GPU entry (1..64). The test never selects a CPU runtime
or silently falls back to the CPU. It re-enumerates the driver in the new
process, checks the selected device type, prints its reported name, creates
a single-device context, compiles the embedded source and executes exactly
four fixed 17-hash fixture ranges (68 total). Each of the 68 returned digests
is compared to the CPU reference; a mismatch is a failure. Unavailable drivers
or missing devices return a nonzero exit status. A driver can hang during
initialization; this CLI is for supervised testing and can be terminated by
the operator. No sustained GPU workload, automatic retries, thermal/power
controls or multi-GPU execution. The Hardware page remains inventory-only;
the desktop does not expose this experimental GPU diagnostic yet.

## Remaining gates

* Compile/run the exact OpenCL source with a CPU driver in CI.
* Test on physical AMD, NVIDIA, Intel and supported Mac devices, using known
  drivers, with vendor-specific APIs such as Metal to be evaluated separately.
* Benchmark and optimize only after validated correctness and thermal/power
  monitoring. Add per-device controls and cancellation before sustained work.
* The external ZEEV testnet node/wallet and operator-confirmed payout/share
  acceptance gates remain separate. No real pooled mining is performed.

API/reference notes:
- https://registry.khronos.org/OpenCL/specs/unified/refpages/man/html/clCreateProgramWithSource.html
- https://registry.khronos.org/OpenCL/specs/unified/refpages/man/html/clCreateCommandQueue.html
- https://nvlpubs.nist.gov/nistpubs/FIPS/NIST.FIPS.202.pdf
