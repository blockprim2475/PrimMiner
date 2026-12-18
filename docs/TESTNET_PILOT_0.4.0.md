# PrimMiner 0.4.0-alpha — developer testnet pilot

This branch retains the existing verified Windows baseline and adds a testnet
diagnostic panel in Pools. The existing Python protocol client is bundled as an
app-local PyInstaller helper; the Qt process invokes it directly without a shell.
The native C++ CPU engine still performs the proof-of-work. Close other intensive
applications during the bounded diagnostic. Continuous mining is not enabled.

## Validation
- Linux: reference engine and vectors compiled with GCC; reference checks passed.
- 7 stratum and 8 pilot tests passed, including independently computed local share
  digest, subscription-only probe, and stale-job handling.
- Windows CI must build, run these tests, verify the frozen helper against a
  localhost fixture and launch the packaged dashboard and panel offline.
- No live testnet acceptance or payout is established. No mining on CI runners.

## Testnet operator information needed
The node source documents node P2P/RPC/API ports, which are not Stratum ports.
The pool implementation is separate. Obtain a deployed, confirmed testnet-only
listener hostname, port, TCP/TLS, share multiplier, and a sufficiently low share
difficulty for the bounded reference CPU test. Obtain your own valid public
testnet payout address from the testnet wallet. Never share wallet secrets.
The same address prefix is used by the node's mainnet and testnet, so syntax alone
is not evidence of chain identity. Do not borrow an address from the source tree.

## Windows controlled test
1. Extract the entire verified alpha ZIP and launch PrimMiner.exe.
2. Benchmark offline if desired. In Pools, enter the confirmed Stratum listener,
   select the verified transport and attest its testnet identity.
3. Probe pool. Review subscription, live difficulty, job and timing data.
4. Obtain operator approval for a controlled low-difficulty pilot. Enter the
   public testnet address and confirmed multiplier, set the CPU budget
   (1-1,000,000 hashes), attest again, and run one-share pilot.
5. Verify any acknowledgement in independent pool logs. No candidate, stale job,
   rejection or missing acknowledgement is NOT proof of a successful test.
   No automatic retry. Do not interpret an accepted share as a payout.

Then implement controlled continuous CPU mining, safe stop and telemetry, followed
by GPU device work, real Windows desktop validation and cross-platform packages.
macOS and Linux remain first-class targets. Copper Dark remains the default.
The $4.95 complete Heritage Collection and $9.95 separate premium interfaces are
planned cosmetic downloads, not mining feature gates.
