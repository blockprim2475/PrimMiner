# Local testnet node preflight (source-only development diagnostic)

This helper is optional, separate from the PrimMiner desktop app, and does
not need a wallet. It never starts, stops, reconfigures or mines with a
node, connects to a pool, or submits a share. The tool is not packaged as
a Windows executable. It is intended to run inside the same Ubuntu/WSL
or Raspberry Pi Linux instance as a dedicated local node.

## Inspected source

ZEEV-Platform/blockcoreZeev, pinned source commit
5413b01e53c5a9ed66be1e4847cf1e8d1348fb1b (the lab's build base):
- [FullNodeController](https://github.com/ZEEV-Platform/blockcoreZeev/blob/5413b01e53c5a9ed66be1e4847cf1e8d1348fb1b/src/Features/Blockcore.Features.RPC/Controllers/FullNodeController.cs):
  getblockchaininfo provides consensus blocks, headers, best block hash,
  initial-block-download status and a main/non-main chain label;
  getinfo separately reports network.IsTest(), consensus blocks and protocol
  version; getnetworkinfo reports local agent, protocol and peer count.
- [ConsensusRPCController](https://github.com/ZEEV-Platform/blockcoreZeev/blob/5413b01e53c5a9ed66be1e4847cf1e8d1348fb1b/src/Features/Blockcore.Features.Consensus/ConsensusRPCController.cs):
  getblockhash(0) only reads the genesis block hash.
- [IBD implementation](https://github.com/ZEEV-Platform/blockcoreZeev/blob/5413b01e53c5a9ed66be1e4847cf1e8d1348fb1b/src/Blockcore/Base/InitialBlockDownloadState.cs):
  validates checkpoint height, tip age and minimum chainwork.
- [RPC request](https://github.com/ZEEV-Platform/blockcoreZeev/blob/5413b01e53c5a9ed66be1e4847cf1e8d1348fb1b/src/Features/Blockcore.Features.RPC/RPCRequest.cs),
  [middleware](https://github.com/ZEEV-Platform/blockcoreZeev/blob/5413b01e53c5a9ed66be1e4847cf1e8d1348fb1b/src/Features/Blockcore.Features.RPC/RPCMiddleware.cs),
  [response formatter](https://github.com/ZEEV-Platform/blockcoreZeev/blob/5413b01e53c5a9ed66be1e4847cf1e8d1348fb1b/src/Features/Blockcore.Features.RPC/RPCJsonOutputFormatter.cs):
  JSON-RPC 1.0 request, echoed ID, explicit null error on success.

## Running it

With the local lab node running, use the source checkout containing this
helper, from a second Ubuntu terminal:

```bash
python3 tools/lab_node_preflight.py --conf "$HOME/primminer-lab/zeev.conf" --confirm-local-testnet
```

The config must be the dedicated simple local config, with testnet=1,
server=1, explicit rpcport, rpcbind=127.0.0.1 (or with the same port),
rpcallowip=127.0.0.1, and local RPC credentials. On POSIX its owner must
be the current user and it must not be group/world accessible (0600
recommended). The helper reads the credentials directly from that file
and does not print them or put them in command-line arguments. **Never
paste the config file, password, wallet seed or private keys into chat.**
This checks the supplied file, not every effective daemon option or actual
firewall exposure. Do not enable broad RPC binds or port forwarding.
The helper refuses included/sectioned configs, regtest, duplicate
security-sensitive options and non-loopback bind/allowlist declarations.
Other general config syntax and IPv6 are intentionally not supported.

The HTTP connection is fixed to IPv4 loopback (no proxy/redirect handling).
Only four read-only methods above are available. Each socket operation
has a finite timeout and the response size/nesting are bounded; the
timeout is not a hard wall-clock guarantee. Raw RPC responses, credential
values and server error messages are not printed.

Optional: if a testnet genesis hash has been independently confirmed
from the operator/source, add `--expected-genesis HEX`. A match is
reported separately; without it, a network label and agent only attest
what the local node reported. In either case this does not authenticate
the remote P2P network or establish production readiness.

## Meaning of results

- Exit 0: **sync gate passed** — testnet and pinned agent/protocol
  reported, nonzero consensus height equals headers, IBD false, peer
  count positive, a later consensus sample has the same height, and
  optional expected genesis matched. It is a point-in-time conservative
  synchronization check, not a guarantee the chain is current or
  correct. Recheck if blocks arrive between samples.
- Exit 3: still syncing, no peers, genesis-only, or inconsistent height
  samples; reasons are in the safe JSON report. Keep the node running.
- Exit 1: local config, RPC, network identity, or schema check failed.
  A build may differ from the pinned API; do not guess which chain it is.
- Exit 2: invalid CLI arguments.

Even with exit 0, MiningCore must be built and reviewed independently,
pool settings and wallet address verified, and fresh actual protocol
acceptance tested with explicit authorization. There is no automated
mining or payment action.

## Test evidence

```bash
python3 tests/test_lab_node_preflight.py
```

Eight test groups passed locally (Linux x64, Python 3.12); tests exercise
both ready and syncing states, height races, no peers, wrong chain and
genesis, malformed fields, HTTP redirect/401 and RPC error/duplicate/
oversized/malformed payloads, restrictive config, CLI exit codes and
secret-free outputs. Synthetic credentials and a loopback HTTP fixture
only. Added to the cross-platform CTest suite for future CI. No actual
ZEEV node or public endpoint has been accessed, so compatibility and
live-node behavior must still be confirmed on Erik's WSL instance.
