# PrimMiner 0.4.2-alpha — bounded offline CPU session

The dashboard invokes the independently reference-tested parallel CPU scanner
using disjoint batches of at most 4,096 fixture nonces. It allocates no jobs
from a pool, requires no wallet, submits no shares and does not earn coins.
No automatic startup, background service or automatic restart is present.
Defaults are one worker and 30 seconds; workers are capped at 32 and detected
hardware concurrency, and sessions at a selected 1–120 seconds or 25 million
hashes, whichever is reached first. Stop and duration are checked between
batches; a running batch can finish beyond the deadline. The scanner creates
worker threads per batch, so its measured rate includes scheduling overhead.
A fresh control object is created for every session.

The dashboard samples completed hash counters every 250 ms using monotonic
elapsed time, and presents the completed count, actual worker count,
instantaneous and average rate, elapsed time and reason for stopping. A final
aggregate average is displayed when the session is finished; the chart keeps
up to 60 recent measured samples. Accepted/rejected shares and rewards remain
unavailable. A quick reference benchmark is still available. Local hashing
sessions and testnet diagnostics are mutually exclusive within the app.

Tests cover non-divisible exact hash limits with multiple worker counts,
pre-start/in-flight cancellation, input bounds, reference digest/range checks,
independent localhost protocol fixtures, packaged CLI execution, and Qt
offscreen GUI Start/Stop execution. CI does not connect to a public pool.
Temperature, fan, CPU utilization, power limits and GPU/ASIC mining are
not yet implemented. The application does not auto-throttle. Windows is
the current packaged test target; the portable source retains macOS and
Linux support but those desktop packages are not yet validated.

Next milestone: operator-provided compiled testnet wallet/node and a verified
payout address, followed by explicit pool operator confirmation of a bounded
pilot share and payout path. Continuous live mining must account for job
replacement, stale work, reconnect policy, share-result reconciliation and
hardware safety; those are not part of this offline session.
