# PrimMiner 0.4.13-alpha — variable-job GPU pilot (internal)

0.4.12 physical test (Windows 11, GTX 1080 Ti, NVIDIA 560.94):
1,024 nonces, one stale batch discarded, one accepted, one rejected and
one unknown mock acknowledgement, no retries, exit 0. No public network.

## Physical validation gate

Extract the complete Windows build, close PrimMiner and competing GPU work,
and run `Run-GPU-Variable-Pilot.cmd` only if fresh discovery identifies the
intended GPU as entry 1. The prompt is opt-in. For another entry, use
the packaged diagnostic helper's `gpu-pilot-fixture` mode with explicit
`--core`, `--gpu-index` and `--confirm-gpu`. No public host, payout or
network arguments are accepted in this mode. Report the entire JSON and
exit code. Expected: 1,024 target nonces, one stale batch discarded, three
mock shares (one accepted, one rejected, one unknown), zero retries, exit 0.
This is a new validation, not the earlier fixed GPU mock scan.

## Working path and restrictions

The native CLI accepts one inspected node header and strict target, with
no more than 2,048 contiguous nonces in a batch. It requires explicit
local-GPU confirmation, a fresh exact NVIDIA telemetry match and reported
temperature below 75 C before/around dispatch and verification. Every
batch runs 68 digest checks and 51 edge flags; every target flag is compared
against CPU results and the first qualifying digest is independently
rehashed in Python. A failed check ends the attempt, with no CPU fallback.
Read-only thermal checks are advisory and cannot guarantee hardware safety;
a blocked driver may outlast a native call. The helper uses a subprocess
watchdog (up to 12 seconds per batch).

The variable-work pilot uses the inspected Stratum message/header formats
from 0.4.1, rejects unsupported jobs, discards queued stale jobs and
difficulty changes, avoids overlap on a repeated job, and submits no more
than one candidate. An unconfirmed submission is unknown, not rejected
or retried. A job update can race the send; the pool is authoritative.

Public mode `gpu-pilot` is separate from the local fixture and desktop UI.
It is restricted to previously documented ZEEV GPU testnet profile
testpool.zeevcoin.com:13038, not independently verified as deployed.
Do not use until the local physical fixture passes, the operator confirms
the testnet listener/transport and share multiplier, and the user
independently confirms ownership of a public testnet Base58 payout address.
Witness addresses are deliberately excluded because the HRP is shared.
The helper requires explicit --confirm-testnet, --confirm-payout,
--confirm-gpu, --confirm-local-fixture (user attestation), --confirm-submit,
and --multiplier, plus host, port, worker, core and GPU index.
The source default multiplier is not evidence of deployed settings.
No public payout address is provided. No live connection occurred in CI.

Limits: eight batches, 8,192 nonces total, up to 2,048 per batch, up to
30 seconds after authorization including job wait and acknowledgement
(network setup/authentication has separate finite timeouts). Lower limits
may be selected. No share is guaranteed in this budget. TLS only if the
operator confirms TLS capability; do not silently downgrade.

No continuous or background mining, wallet keys, automatic retries,
mainnet mode, remote hardware management or ASIC mining. Hardware GUI
and pool profiles remain unchanged. CI uses local socketpairs, CPU
surrogates and Linux CPU OpenCL runtime; physical GPU results are a
separate gate. No performance, earnings or payout claims.
