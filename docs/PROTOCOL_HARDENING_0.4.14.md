# PrimMiner 0.4.14-alpha — protocol hardening (internal)

Base: main ae749d7675b223bd79c159ee63c229f4f14ebc8a (0.4.13-alpha).
No change to payout policy, profile restrictions, hardware/workload caps,
GPU thermal gates, kernel, licensing, or continuous mining status.

## Changes

- Shared Stratum JSON parsing rejects duplicate keys, nonfinite constants
  and numbers overflowing to infinity, nesting beyond 32 levels, invalid
  UTF-8, and parser recursion failures. Brackets and escaped quotes in
  strings are handled normally.
- CPU bounded pilot records accepted only on JSON true, rejected only on
  JSON false, unknown on malformed/missing/lost/error acknowledgement, and
  not submitted when the scan found no candidate or stopped before send.
  No automatic retries. Submission attempted but not confirmed is
  deliberately conservative: do not infer the pool received the share.
- One 45-second CPU post-authorization budget includes initial job wait,
  queued notifications, scans and acknowledgement. The native subprocess
  timeout is capped at remaining budget (and at 15 seconds). No new
  submission starts after that deadline. A late completed batch can count
  its validated nonce count but cannot submit. A timed-out native process
  contributes no completed count. OS/process/driver scheduling and cleanup
  can extend wall-clock duration; this is not a hard real-time guarantee.
- CPU and variable GPU native replies are bounded to 4096 characters;
  fixed GPU mock replies to 32768 characters, checked after capture.
  All four native scan adapters use explicit strict UTF-8 decoding and
  the same strict JSON object parser. Bounded CPU replies must explicitly
  contain nonce (including null for a full no-hit scan). Existing
  candidate verification and GPU workload limits remain unchanged.

## Local evidence

On the development Linux x64 workspace, rebuilt the 0.4.13 native core
sources (same compute behavior; version strings updated in this PR) with
g++ C++20, -O2, pthread, libcrypto and libdl; generated the embedded
OpenCL header directly from its checked-in template and kernel.
CMake was not installed in this workspace, so no local CTest, Qt,
packaging, Windows, macOS or physical OpenCL claims are made.

Executed these Python regression suites using that native CLI:
- test_pilot.py: 15 tests passed, including 9 acknowledgement outcomes,
  3 overdue/timeout cases, malformed pool JSON and native-reply regression
  fixtures. The new regression initially failed (16 assertion failures
  and 2 errors); after hardening, four adapters reject ambiguous,
  nonfinite, deeply nested, invalid UTF-8, non-object and oversized
  synthetic output before any submit call. Unambiguous GPU-adapter
  output is also accepted at the parser boundary.
- test_stratum.py: 7 passed.
- test_gpu_pilot.py: 6 passed with a CPU reference surrogate.
- test_gpu_mock_pool.py: 4 passed with a CPU reference surrogate.
- test_gpu_cli_bounds.py: all 11 rejection cases plus invalid target
  fixture index checks passed before device access.

All pool exchanges were loopback/socketpair fixtures. No public pool was
contacted, no accepted real mining shares, no payout, no wallet secrets.

## Remaining gates

Cross-platform core and Windows portable GitHub Actions must pass on
this branch. Re-run the packaged local GPU fixture on real hardware when
available. The 0.4.13 physical GTX 1080 Ti result reported by the operator
was 1024 nonces, one stale batch, one accepted/rejected/unknown mock
acknowledgement each and zero retries; this is not a 0.4.14 hardware test.
No private/public live GPU submission is newly enabled. Wait for the
testnet node to fully synchronize, verify private pool configuration,
pinned dependencies, and operator-controlled public testnet payout address
before a separate explicitly authorized real-share test.
