# PrimMiner 0.4.1-alpha — published testnet profiles

Builds on the successful 0.4.0-alpha Windows package. The test remains
bounded, opt-in, and limited to at most one CPU share. No autorun or background
mining; continuous mining, GPU/ASIC execution, payouts and mainnet are not
implemented. The public testnet has not been contacted in automated tests.

## Published listeners (checked December 16, 2026)
Source: https://testpool.zeevcoin.com/connect.html

| Device profile | Host | TCP port | Alpha operation |
|---|---|---:|---|
| CPU | testpool.zeevcoin.com | 13037 | Probe; controlled one-share pilot |
| GPU | testpool.zeevcoin.com | 13038 | Probe only |
| ASIC | testpool.zeevcoin.com | 13039 | Probe only |
| High-performance ASIC | testpool.zeevcoin.com | 13040 | Probe only |

All use TCP (plaintext). The page specifies a public ZEEV payout address and an
empty password. Client sends an empty password and no credentials for a probe.
CPU preset is prefilled but never auto-connects. A custom testnet CPU listener
is optional. The published GPU/ASIC ports are ineligible for a CPU pilot in
both the GUI and helper. Publication of these details is not verification of a
successful live connection.

## Payout validation
Inspected upstream source (read-only):
- https://github.com/ZEEV-Platform/blockcoreZeev/blob/zeev/src/Networks/Blockcore.Networks.ZEEV/ZEEVTest.cs
- https://github.com/ZEEV-Platform/blockcoreZeev/blob/zeev/src/Networks/Blockcore.Networks.ZEEV/ZEEVMain.cs
- https://github.com/ZEEV-Platform/blockcoreZeev/blob/zeev/src/Blockcore/NBitcoin/DataEncoders/Base58Encoder.cs
- https://github.com/ZEEV-Platform/blockcoreZeev/blob/zeev/src/Blockcore/NBitcoin/Crypto/Hashes.cs
- https://github.com/ZEEV-Platform/blockcoreZeev/blob/zeev/src/Blockcore/NBitcoin/UInt256.cs
- https://github.com/ZEEV-Platform/miningcore/blob/zeev/src/Miningcore/Blockchain/ZEEV/ZEEVPool.cs

Testnet Base58 versions: 66 (public-key hash) and 127 (script hash). A
20-byte payload and first four bytes of double SHA3-256 are checked. Mainnet
versions 80 and 142 and the secret-key version are rejected. The node shares
the zv witness HRP across networks, so a checksum-valid lowercase version-0
zv1 address does not establish network or ownership. We conservatively reject
unverified witness versions. Address format is not proof of payout support.

Private integration note for owner/operator: the inspected Miningcore
OnAuthorizeAsync implementation calls its address validator but then sets
IsAuthorized true independently of the result. Confirm which revision is
deployed and review the authorization logic with the pool maintainer. Never
treat a successful authorization response as independent destination validation.
Use only your own independently confirmed testnet receiving address. This
finding concerns repository source, not a claim about the deployed listener.
No invalid address was sent to the live system.

## First test on Windows
1. Extract the entire ZIP, launch PrimMiner.exe, open Pools, keep CPU selected.
2. Confirm testnet-only endpoint, click Probe pool, and confirm the dialog.
3. Save the diagnostic result. No payout address is needed for the probe.
4. For a share pilot, obtain operator confirmation of the multiplier and a
   suitable low-difficulty CPU listener, and independently verify your own public
   receiving address in the testnet wallet. After a successful same-endpoint
   probe, fill address and multiplier and confirm both checkboxes.
5. Run the one-share pilot only when authorized. Verify acceptance against the
   operator's logs. A no-candidate response is not a failure of connectivity or
   evidence of an accepted share. No retry on uncertain acknowledgment.

Linux vector checks and 16 protocol/readiness tests passed; Windows packaging
gates include the same offline tests, frozen-helper local mock-pool test, and
offscreen GUI preset check. No real mining on CI. Real Windows desktop
inspection, live subscription, share acceptance, and payout are still open.
