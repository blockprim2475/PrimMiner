# Private MiningCore lab: offline staging policy

This developer-only check prepares a **disabled draft**, not a runnable pool
configuration. It neither starts MiningCore nor connects to a node, database,
Stratum server, wallet, GPU, or public network. A pass only confirms that the
file satisfies this narrow PrimMiner staging policy. It is not a security
audit, runtime readiness result, proof of chain identity, or permission to mine.
Do not change the activation flags or start the pool as part of this check.

## Source basis (reviewed December 21, 2026)

The ZEEV MiningCore default-branch head was
[`084aec5e6b9688fda191d10061481f5188715ee2`](https://github.com/ZEEV-Platform/miningcore/commit/084aec5e6b9688fda191d10061481f5188715ee2).
These are source observations, not tests of a built upstream application:

- [Configuration schema](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/config.schema.json)
  and [configuration classes](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/Configuration/ClusterConfig.cs):
  the draft uses the actual camelCase fields, one pool, one daemon, and one
  numeric Stratum port key. The policy intentionally rejects even upstream
  valid optional settings, including extensions and alternate casing.
- [Program.cs: startup and validation](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/Program.cs#L440-L449):
  upstream rejects a configuration with no enabled pool. That is intentional
  here. Both `enabled` and `enableInternalStratum` are false;
  [ZEEVPool.cs](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/Blockchain/ZEEV/ZEEVPool.cs#L371-L379)
  uses the latter flag to gate internal Stratum behavior. No pool launch is
  authorized by this draft even though the intended listener settings are checked.
- [Program.cs: API startup](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/Program.cs#L130-L140)
  enables the API when its config is absent. Explicitly disable it, notifications,
  and payment processing at both cluster and pool levels. Disallow relays,
  custom templates, external endpoints and reward recipients.
- [Program.cs: background services](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/Program.cs#L283-L313)
  registers share recording/receiving and stats recording without a share relay,
  even if payments are off. The
  [dummy connection factory](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/Persistence/Dummy/DummyConnectionFactory.cs)
  throws on connection open. Therefore plan for local PostgreSQL persistence
  rather than assuming payment processing off eliminates the database.
- [Program.cs: PostgreSQL construction](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/Program.cs#L825-L869)
  interpolates database fields into a connection string and writes that string
  at Debug level. Require restricted ASCII field syntax (no separators, quotes,
  or control characters), different local RPC/database passwords, and Info-only
  console logging. These checks reduce risks; they cannot guarantee that all
  upstream errors or logs are free of secrets.
- [ZEEVPool.cs: authorization](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/Blockchain/ZEEV/ZEEVPool.cs#L108-L111)
  calls address validation yet sets authorization true independently of its
  result. An authorization acknowledgment is not proof of a valid address.
- [ZEEVJobManagerBase.cs: startup](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/Blockchain/ZEEV/ZEEVJobManagerBase.cs#L408-L446)
  checks a block template and sends a method-existence probe for `submitblock`.
  Disabling payouts does **not** make a running pool a read-only RPC client.
  This is why upstream must not be launched as a diagnostic.
- [Coin templates](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/coins.json)
  define `zeevcoin` in the `zeev` family. The metadata includes unrelated
  Bitcoin links; do not use it as evidence of network identity. The
  [project file](https://github.com/ZEEV-Platform/miningcore/blob/084aec5e6b9688fda191d10061481f5188715ee2/src/Miningcore/Miningcore.csproj)
  targets .NET 8 and references bundled Blockcore assemblies and pinned NuGet
  versions (for example Npgsql 6.0.13). Restore, build reproducibility, binary
  provenance, compatibility with the node, and dependency advisories still
  require independent review; no upstream executable or dependency was run.

## Draft shape

The following is illustrative and **not a valid config as written**. The
angle-bracket strings are intentionally rejected by the checker. Use only
public testnet address data and independently generated local service passwords;
never place passwords, wallet seed phrases, private keys, or the actual local
configuration into Git, chat, screenshots, or an issue. The validator checks
address format only, using PrimMiner's existing testnet Base58Check rule. It
rejects a worker suffix and the shared `zv1` witness prefix.

```json
{
  "clusterName": "primminer-private-lab",
  "logging": {"level": "Info", "enableConsoleLog": true},
  "api": {"enabled": false},
  "notifications": {"enabled": false},
  "paymentProcessing": {"enabled": false},
  "persistence": {
    "postgres": {
      "host": "127.0.0.1",
      "port": 5432,
      "database": "primminer_lab",
      "user": "primminer_db",
      "password": "<local-database-password>",
      "tls": false
    }
  },
  "pools": [{
    "id": "primminer-private-lab",
    "coin": "zeevcoin",
    "enabled": false,
    "enableInternalStratum": false,
    "address": "<public-testnet-base58-address>",
    "ports": {
      "16037": {
        "listenAddress": "127.0.0.1",
        "difficulty": 1,
        "tls": false,
        "tlsAuto": false
      }
    },
    "daemons": [{
      "host": "127.0.0.1",
      "port": 31350,
      "user": "primminer_rpc",
      "password": "<different-local-rpc-password>",
      "ssl": false,
      "http2": false
    }],
    "paymentProcessing": {"enabled": false}
  }]
}
```

Ports here are examples only; all three must be distinct integer ports
1024–65535, and the Stratum object key must be canonical decimal. Use the
operator's actual private RPC port, not a public pool port. Difficulty 1 is a
fixed **staging placeholder**, not a recommended mining difficulty or a
validated live share target. Variable difficulty, proxies, TLS, custom
certificates and every unlisted field are excluded from this deliberately
minimal disabled profile. Plain transport is confined to exact IPv4 loopback in
the draft; that does not prove actual host bindings, host isolation, WSL
forwarding, listener ownership, or absence of other untrusted local processes.

For the offline check only, save the draft outside the repository, with private
permissions (current user ownership and no group/other permissions on POSIX).
On Windows restrict the file ACL to the operator; the tool cannot verify the ACL.
All input is read locally; no values, secrets, file path, or address are echoed.

```sh
python tools/lab_pool_config_check.py --config /path/to/private-disabled-draft.json
```

Exit 0 and `staging_policy_passed: true` mean the draft passes; exit 1 means it
was blocked. `launch_authorized`, `runtime_tested` and
`network_identity_authenticated` always remain false. File reads are bounded;
duplicate properties, excessive nesting, malformed JSON, unknown keys and
unsafe settings are rejected.

## Verification and remaining gates

```sh
python -u tests/test_lab_pool_config_check.py
python -m py_compile tools/lab_pool_config_check.py tests/test_lab_pool_config_check.py
```

Synthetic fixtures test policy acceptance, explicit disable flags, public
endpoints, duplicate/unknown keys, secret redaction, invalid addresses, local
credential syntax and database connection string injection, port collisions,
bounded file reads, and non-invocation of socket/process APIs. The accepted
synthetic fixture also passed independent Draft 7 validation against the pinned
upstream schema in the development environment; no schema download or third
party dependency is needed by the checked-in policy tool or tests. Upstream
startup validation would still intentionally reject the disabled profile.

Before any later supervised private integration test: confirm local node
identity/sync using the separate read-only preflight; independently review
upstream build/dependencies and actual database and network isolation; verify
the exact Stratum job, multiplier, acknowledgments and cancellation
semantics against a private fixture; obtain operator approval. No live share,
payment, physical device, or upstream process has been tested by this step.
