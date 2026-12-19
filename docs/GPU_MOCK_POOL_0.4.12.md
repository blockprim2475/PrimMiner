# 0.4.12-alpha — Private mock-pool protocol gate

This gate follows a fixed target-search hardware validation. No public
testnet or mainnet connection, payout destination, seed, wallet, remote
miner, configurable job, arbitrary difficulty, or sustained workload is
provided by the new command.

Two synthetic node-layout jobs use fixed extranonces, zero roots,
distinct timestamps, 256 nonces per dispatch, and an exact target derived
from the mock difficulty 1e-8 (multiplier 1). Independent Python reference
hits are job A: 12, 110, 123, 132; job B: 39, 143, 186. Each bounded
OpenCL scan checks 68 digest fixtures, 51 boundary target flags, exact
target flags and independently rehashes every positive with C++. The
Python client independently reconstructs the job and checks every hit
and digest again. Exact NVIDIA GPU sensor identity and a valid temperature
below 75 C are required before/between physical GPU dispatches. The cutoff
is not a guarantee against hardware damage. No writable GPU controls.

The app-local Python diagnostic opens three private socketpairs, using
the same Stratum Session subscribe/auth/notify/submit code as the CPU
pilot. On Windows, socketpair uses private localhost TCP; no public
listener, hostname, configurable port, or external network. A server
thread supplies only the fixed jobs. The first session replaces A with
B while the scan is outstanding; the stale A batch is discarded after
observing the queued notification. B is independently verified again
immediately before submit. The server independently checks the exact
current job, nonce, timestamp and synthetic worker payload. Separate
sessions return acceptance, rejection or close before acknowledgement.
The last is unknown, never classified as rejection or retried.

Expected completion: four 256-nonce scans, 1 stale batch discarded,
3 mock submissions, 1 accepted, 1 rejected, 1 acknowledgement unknown,
0 automatic retries. Each native CLI subprocess has a 20 second watchdog;
the local socket server and waits are bounded. Run from the terminal with
other PrimMiner GPU/CPU tests closed. The Windows portable archive includes
Run-GPU-Mock-Pool.cmd (entry 1 only with explicit confirmation).
Other indexes: use the packaged diagnostic helper's gpu-mock-pool
--core <path> --gpu-index N. The physical GPU backend is not substituted
with a CPU fallback. Stop if the host becomes unstable or unusually hot.

CI uses a C++ CPU reference scanner surrogate to exercise socket protocol
state and independent Python validation. The C++ kernel shim checks
both mock jobs, and Linux CPU OpenCL runtime CI dispatches the real
target kernel for both. Neither is physical GPU evidence. The packaged
helper's invalid index/endpoint/worker options are rejected in Windows CI.
Physical validation and actual GPU-to-public-testnet session integration
are separate gates. The live CPU pilot is not modified to accept GPU
scanners; the new route is mock-only.
