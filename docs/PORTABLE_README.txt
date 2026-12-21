PrimMiner by BlockPrim | 0.4.14-alpha | Windows x64
=====================================================
1. Extract the ENTIRE portable ZIP into a local folder.
2. Double-click PrimMiner.exe. Keep all DLLs, diagnostics and platforms folders.
3. In Mining, choose CPU workers and duration, then click Start CPU test.
   Stop requests cancellation after the current bounded batch. The hashrate
   chart, completed hashes, worker count and elapsed time are measured.
   Quick benchmark retains the short single-thread reference test.
   Sessions are local-only and stop at the chosen duration (max 120 seconds)
   or 25 million hashes (the running batch finishes first). No temperature monitoring or throttle.
   Start conservatively; stop the test if your machine becomes too hot.
4. Open Hardware to view measured host CPU load and click Discover local GPUs.
   The optional OpenCL query lists driver-reported entries. Select one and
   click Run GPU benchmark to perform an explicit local test: 68 verified
   self-check digests followed by 4096 verified benchmark digests. There
   are no live jobs, accepted shares or mining rewards. Cancel terminates
   the helper; a 30-second UI timeout applies. Rediscover for another test.
   No network discovery or fleet management is included.
5. Open Pools for developer-only testnet diagnostics. The CPU profile is prefilled with
   testpool.zeevcoin.com:13037, TCP, as on the pool connection page.
   GPU/ASIC profiles are probe-only. No network action occurs at startup.
6. Verify testnet identity, then click Probe pool. It subscribes without
   authorizing or submitting a share.
7. For an authorized low-difficulty test, enter your own public testnet payout
   address, confirm the multiplier and hash budget, reconfirm testnet identity,
   and independently confirm wallet ownership (payout checkbox),
   then click Run one-share pilot. No keys or seed phrases. No auto-retry.
8. Verify any acceptance independently in the pool operator's testnet records.

The probe and pilot are explicit, bounded diagnostic actions, not continuous
mining. A normal pool target may yield no candidate in this CPU budget.
No background mining, autostart, continuous GPU/ASIC mining or wallet is provided.

New: Hardware > Read GPU sensors (NVIDIA NVML only; exact device identity required).
Run monitored test defaults to 5 seconds at low intensity, requires a valid
temperature below 75 C, and stops scheduling batches at/above that limit or
if readings disappear. The cutoff is not a hardware safety guarantee. All
digests are CPU-verified, and no fan, clock or power settings are changed.
The monitored, target-search and GPU mock scans have the thermal guard; the old short benchmark is unchanged.
0.4.7 reuses buffers and adapts High intensity between 512 and 4096 digests
per dispatch. Low/Medium retain 128/256 and 10/5 ms pauses. The measured
short profile remains capped at 10 measured seconds; each batch finishes before the
next, and an in-flight driver call can extend total time. The summary
separates dispatch/read, CPU verification and full-loop rates.
New in 0.4.9: select CPU verification workers 1, 2, 4 or 8 (default 1).
The worker count is limited to reported logical processors. Every digest
must still match. Select a hash cap: Standard (1,048,576; default) or
Extended (4,194,304). No arbitrary larger budgets. Both stop at the
requested duration or cap, whichever comes first. Use the Standard cap
first and compare 4 and 8 workers separately. CPU temperature is not a workload guard; do not continue if the host becomes unstable or unusually hot.
Extended is opt-in, not a sustained mining test. The GPU temperature
guard and 4096-digest batch maximum are unchanged. The final summary
reports requested/effective workers, duration and cap, and phase rates.
See docs/GPU_EXTENDED_DIAGNOSTICS_0.4.9.md in the source repository.
New in 0.4.10: Hardware > Start CPU monitor (opt-in). Windows reads
a compatible local LibreHardwareMonitor WMI provider only if already
available. No driver installation or elevation is requested. If the
provider or CPU sensors are missing, temperature is Unavailable.
CPU sensor details shows labelled readings, query timestamps and recent
history. This is advisory, not automatic CPU thermal protection, and
polling may affect benchmark performance. Do not install an old or
privileged driver just to enable this feature.
See docs/CPU_THERMAL_0.4.10.md in source.
New in 0.4.11: Hardware > Run GPU target search (fixed 8192 nonces).
New in 0.4.12: close PrimMiner and other GPU workloads; double-click
Run-GPU-Mock-Pool.cmd to explicitly test GPU entry 1 through three private
local socketpair sessions. Select Y only if entry 1 is the intended GPU.
Alternatively invoke the diagnostic helper with gpu-mock-pool --core
<app-local primminer-cli.exe path> --gpu-index N from a terminal.
Only fixed synthetic jobs/targets, no host or payout options. The expected
result is 1024 target nonces, 1 stale batch discarded, 3 local mock
submissions: 1 accepted, 1 rejected, 1 acknowledgement unknown; 0 retries.
The tool ends after this bounded suite. No live mining or rewards.
See docs/GPU_MOCK_POOL_0.4.12.md in source.
New in 0.4.13: close PrimMiner and other GPU workloads; double-click
Run-GPU-Variable-Pilot.cmd for the private local variable-job GPU validation.
Choose Y only if entry 1 is the intended device. Same expected counters as
0.4.12, now through the variable-job scanner. Provide the complete JSON and
exit code. No pool endpoint, payout address or public network connection.
Do not run the separate operator-gated testnet CLI pilot before this
physical fixture passes and the pool operator confirms settings.
See docs/GPU_TESTNET_PILOT_0.4.13.md in source.
New in 0.4.14: the bounded CPU pilot uses one deadline for the post-authorization
job wait, native scans and acknowledgement. A non-boolean or missing share
response is unknown, not rejected; no automatic retry. Strict JSON rejects
ambiguous replies. This is a protocol-hardening alpha, not continuous mining.
See docs/PROTOCOL_HARDENING_0.4.14.md in source.

Longer monitored offline diagnostics (internal alpha):
In Hardware, discover your local GPU, select intensity and CPU verification
workers, choose Duration (1–10 s, 60 s, or 300 s), then click the same Run
monitored test button and explicitly confirm. The 60-second cap is 134,217,728
digests; the five-minute cap is 671,088,640 digests. These longer durations
select their caps automatically; the short Standard/Extended caps are
available only for 1–10 seconds. Start with short Standard; validate the full
minute on hardware before five minutes. Each test ends at its duration or
cap, whichever comes first. Setup is outside measured time and an in-flight
driver call may extend it. Every synthetic digest is verified.
Exact NVIDIA sensor identity and valid temperature below 75 C remain required
before and between batches. CPU temperature is advisory, not a workload guard.
Stay with the computer; cancel if it becomes unstable or unusually hot.
Cancel terminates the helper and accepts no completed result. UI watchdogs of
100/340 seconds for the long tests include setup and cleanup; they cannot
guarantee interruption of a stalled driver. Full five-minute samples are retained.
Read the stop reason: hitting the hash cap does not prove the full duration.
The report separates host enqueue, blocking read plus kernel wait (not
kernel-only or transfer-only), CPU verification, other loop time, telemetry
sample count and highest sampled GPU temperature. The log includes sampled
utilization, fan and board power when available.
Optional CLI (explicit confirmation required):
  primminer-cli.exe gpu-monitored-60 INDEX INTENSITY WORKERS --confirm-local-gpu
  primminer-cli.exe gpu-monitored-300 INDEX INTENSITY WORKERS --confirm-local-gpu
No network, pool, wallet, rewards or ASIC access. No automatic repeat.
Thirty-minute profile is not implemented; first validate the five-minute test.

Copper Dark is included free.
Heritage Collection: planned $4.95 USD entire direct-download library.
Other future premium interfaces: $9.95 each. Theme import is not implemented.

Refer to VALIDATION.txt for actual tests. This is an unsigned internal alpha.
Do not bypass Windows security warnings. Verify ZIP SHA256 and contact the
developer if blocked. Do not distribute publicly before license review/signing.
