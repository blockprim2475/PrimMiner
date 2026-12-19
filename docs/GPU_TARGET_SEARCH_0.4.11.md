# 0.4.11-alpha: fixed offline GPU nonce and target search

## 0.4.10 physical test (2026-12-19)

Operator reported 32 completed queries from 16:17:15 to 16:17:46 and 17
from 16:18:36 to 16:18:52 (local time) with the second sequence during the
High / 8-worker / Extended diagnostic setup. Every response consistently
reported CPU temperature and system state Unavailable, optional local
LibreHardwareMonitor WMI source, zero sensor entries. Responsive polling
and missing-data handling are validated on that system; real CPU sensor
availability and CPU thermal protection are not. No GPU diagnostic
summary was supplied for this run. UI clarifies the missing physical
reading; no new drivers or installation requirements.

## First target-search gate

Hardware > Discover local GPUs > select entry > Run GPU target search.
The CLI equivalent is `primminer-cli gpu-target-fixture 1`.
No arbitrary header, target, pool connection, wallet, reward or network
share can be supplied to this command. Fixed 68-digest preflight, then
51 target flags at the upper nonce boundary with all, zero and equality
targets. The main fixture searches exactly 8,192 nonces, in four
2,048-item batches, using a fixed big-endian target 00ff...ff. Each
work-item returns one byte (0 or 1), rather than a full 32-byte digest.
Host compares *every* returned flag to the expected result (detecting
missing and false candidates) and independently rehashes each positive.
The exact expected main-fixture count is 26. A mismatch, incomplete
run, missing/mismatched GPU temperature or temperature >= 75 C is a
failed/blocked test. The hardware UI watchdog is 45 seconds; checks
between batches cannot guarantee immediate interruption of a stuck
driver or prevent hardware damage. GPU results are diagnostic only.

The three target preflight cases are computed using the CPU reference
over 17 nonces each; the main fixture's offsets were generated separately:

```python
from hashlib import blake2b, sha3_256
w=bytearray((i*23+117)&255 for i in range(256))
hits=[]
for i in range(8192):
    w[:4]=(0x02000000+i).to_bytes(4,'little')
    share=bytes(w[:128])
    pad=bytes(a^b for a,b in zip(w[32:64],w[64:96]))
    digest=blake2b(blake2b(share,digest_size=64).digest()+pad+
                    sha3_256(share+pad[:8]).digest(),digest_size=32).digest()
    if digest[0]==0:
        hits.append(i)
print(hits)
```

The portable C++ kernel shim tests exact matching, missing/spurious/
unwritten flags, inclusive equality, nonce-wrap rejection, and rejection
of a forged expected candidate whose independent digest fails target.
Linux CPU OpenCL CI executes both kernel entry points. Windows and
macOS compile the core and run reference fixtures, not physical GPU
validation. Existing localhost CPU Stratum and pilot tests remain
unchanged; GPU candidate submission and accepted/rejected share accounting
are NOT wired into a pool session yet. Next gate: physical GPU target
fixture, then bounded mock-pool integration using independently verified
candidates, freshness checks, and cancellation. Live testnet still needs
operator-confirmed endpoint, supported difficulty/serialization and
payout address verification.
