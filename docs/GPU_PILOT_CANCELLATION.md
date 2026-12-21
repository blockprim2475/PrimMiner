# Bounded GPU pilot: deadline, cancellation, and source-shaped wire fixtures

This increment preserves the existing one-share cap, batch and nonce budgets,
hardware/thermal checks, explicit operator gates, and current pilot endpoint
restrictions. It does not enable a new pool, miner, device, background task,
wallet action, or public network test. No application version or UI change is
made; packaging/release remains an operator decision.

## Cancellation semantics

The 30-second GPU post-authorization session budget includes initial job
receipt, notification processing, native scans, and acknowledgement. Each
native scan receives the lesser of the remaining budget and 12 seconds.

| Event | Submitted | Acknowledgement | Accounting |
|---|---|---|---|
| Native process timeout | false | not submitted | incomplete batch not counted |
| Validated batch completes after deadline | false | not submitted | validated batch counted; no further wait or submit |
| Timeout or Ctrl-C before the submission call | false | not submitted | only validated completed batches counted |
| Ctrl-C or timeout during the submission call | true (attempt possible) | unknown | no automatic retry |
| JSON true without RPC error | true | accepted | acknowledged by mock server only |
| JSON false without RPC error | true | rejected | acknowledged by mock server only |
| RPC error, missing or nonboolean result, wrong id, or lost reply | true (attempt possible) | unknown | no automatic retry |

Submitting a share and receiving its acknowledgement cannot be made atomic
over a network. Here `submitted: true` is conservative once the call
starts; it does not prove the peer received anything. An error response
from the pinned upstream shape is deliberately treated as unknown under
PrimMiner's current acknowledgement policy, even when it carries
`result: false`. A separate future policy could distinguish well-formed
server rejection codes; this change does not silently reinterpret them or
retry them. The caller remains responsible for closing the session/socket.

The timeout governs when new work or submission may begin; this is not a
hard real-time guarantee. OS scheduling, native process cleanup and GPU
driver behavior can extend wall-clock duration. Ctrl-C handling here covers
interruptions inside the post-authorization bounded session, not arbitrary
process termination, UI cancellation, subscription, authorization or
physical device shutdown. A cancelled local fixture is not a successful
physical hardware acceptance run.

## Pinned source and transcript shape

Reviewed December 21, 2026 from the current ZEEV MiningCore default-branch
head [`084aec5e6b9688fda191d10061481f5188715ee2`](https://github.com/ZEEV-Platform/miningcore/commit/084aec5e6b9688fda191d10061481f5188715ee2).
These are synthetic transcripts reconstructed from source, **not** captured
traffic or evidence that the deployed pool runs this exact commit.

- [ZEEVPool.OnSubscribeAsync](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/Blockchain/ZEEV/ZEEVPool.cs#L46-L86):
  response contains the difficulty and notify subscription pairs with the
  connection id, extranonce1, and extranonce2 byte count, followed by
  difficulty and job notifications.
- [ZEEVJobManager.GetSubscriberData and SubmitShareAsync](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/Blockchain/ZEEV/ZEEVJobManager.cs#L189-L241):
  session-assigned extranonce1; extranonce2 size is placeholder length minus
  four; five submission strings in the absence of negotiated version
  rolling. The [constants](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/Blockchain/ZEEV/ZEEVConstants.cs#L49-L52)
  define an eight-byte placeholder and the DIFF1 value.
- [ZEEVJob job parameters and share checks](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/Blockchain/ZEEV/ZEEVJob.cs#L790-L849):
  nine notification fields; eight-character hexadecimal nTime and nonce.
  Existing PrimMiner fixtures reject unsupported nonzero tree/reserved roots.
- [JsonRpcRequest](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/JsonRpc/JsonRpcRequest.cs)
  includes the JSON-RPC 2.0 member and null id for notifications; the
  [response class](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/JsonRpc/JsonRpcResponse.cs)
  omits null error/result members. The [connection](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/Stratum/StratumConnection.cs#L185-L207)
  constructs these objects and appends newline framing in SendMessage.
- [ZEEVPool.OnSubmitAsync](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/Blockchain/ZEEV/ZEEVPool.cs#L156-L209):
  can drop aged submissions without responding; otherwise its success
  response is true before publication. [OnRequestAsync](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/Blockchain/ZEEV/ZEEVPool.cs#L458-L461)
  responds to StratumException with false and an error object. The
  [error object](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/JsonRpc/JsonRpcError.cs)
  contains code/message/data; [codes 20–25](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/Stratum/StratumError.cs)
  include stale, duplicate, low difficulty, unauthorized, and not subscribed.
  The fixture tests this actual object shape, rather than assuming generic
  Bitcoin-style error arrays.

## Test command and interpretation

```sh
python -u tests/test_gpu_pilot_cancellation.py
python -m py_compile tools/gpu_pilot.py tests/test_gpu_pilot_cancellation.py
```

Seven groups use connected socketpairs, a deterministic known-answer
scanner reply, and mocked deadlines/interruptions. They cover a late but
verified batch, remaining-budget timeout cap, job/notification wait failure,
interruption before/after actual synthetic submit send, and source-shaped
handshake/acknowledgements (including notification during ack, code 20–25
error objects, missing result, nonboolean result, wrong id, disconnect).
They explicitly check zero additional requests and zero automatic retries.
No physical GPU scan was performed; the metadata is a synthetic fixture
and only the single candidate digest is verified by the existing adapter.
The ordinary native CLI and GPU pilot fixture tests remain in core CI.

Before real use, merge only after operator review and CI, rebuild the
portable diagnostic, repeat its existing physical local fixture, and
validate the actual isolated pool/node/address/multiplier under separate
authorization. This increment is independent of the pending CPU protocol
hardening and local-lab preflight/staging policy pull requests. It does not
by itself prove live interoperability, node sync, or hardware acceptance.
