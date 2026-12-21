#!/usr/bin/env python3
"""Read-only preflight of the local ZEEV testnet node in the PrimMiner lab.

No wallet access, mining, arbitrary RPC method, remote host, redirect,
credential disclosure or pool connection. A passing sync gate is not
permission to mine and is not an independent chain authenticity proof.
"""
import argparse
import base64
import http.client
import json
import os
from pathlib import Path
import re
import stat
import sys
from dataclasses import dataclass, field


MAX_CONFIG_BYTES = 16384
MAX_RPC_BYTES = 262144
RPC_SOCKET_TIMEOUT = 4
METHODS = {
    "getblockchaininfo": (),
    "getinfo": (),
    "getnetworkinfo": (),
    "getblockhash": (0,),
}
HASH_PATTERN = re.compile(r"[0-9a-fA-F]{64}")


class PreflightError(ValueError):
    """Only fixed, sanitized messages should be included in this error."""


@dataclass(frozen=True)
class LabConfig:
    port: int
    user: str = field(repr=False)
    password: str = field(repr=False)


def load_config(path):
    # Only the simple dedicated lab config from our WSL/Linux setup is
    # supported; do not pretend to parse general node config semantics.
    flags = os.O_RDONLY | getattr(os, "O_NONBLOCK", 0) | getattr(os, "O_NOFOLLOW", 0)
    try:
        fd = os.open(path, flags)
        with os.fdopen(fd, "rb") as source:
            info = os.fstat(source.fileno())
            if not stat.S_ISREG(info.st_mode) or info.st_size > MAX_CONFIG_BYTES:
                raise PreflightError("lab config must be a small regular file")
            if os.name == "posix" and (info.st_mode & 0o077 or info.st_uid != os.getuid()):
                raise PreflightError("lab config must be owned by the current user and private (chmod 600)")
            raw = source.read(MAX_CONFIG_BYTES + 1)
        if len(raw) > MAX_CONFIG_BYTES:
            raise PreflightError("lab config too large")
        lines = raw.decode("utf-8").splitlines()
    except (OSError, UnicodeError):
        raise PreflightError("cannot read private lab config") from None

    values = {}
    keys = {"testnet", "server", "rpcbind", "rpcallowip", "rpcport",
            "rpcuser", "rpcpassword", "regtest", "includeconf"}
    for line in lines:
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        key, sep, value = line.partition("=")
        if not sep or key.startswith("["):
            raise PreflightError("unsupported lab config syntax")
        key = key.strip().lstrip("-").lower()
        if key not in keys:
            continue
        if key in values:
            raise PreflightError("duplicate security-sensitive lab config option")
        values[key] = value.strip()
    if "includeconf" in values or values.get("regtest", "0") != "0":
        raise PreflightError("included config or regtest is not supported")
    if values.get("testnet") != "1" or values.get("server") != "1":
        raise PreflightError("explicit testnet=1 and server=1 required")
    port_text = values.get("rpcport", "")
    if not re.fullmatch(r"[0-9]{1,5}", port_text):
        raise PreflightError("explicit valid RPC port required")
    port = int(port_text)
    if not 1 <= port <= 65535:
        raise PreflightError("invalid RPC port")
    if (values.get("rpcbind") not in ("127.0.0.1", f"127.0.0.1:{port}")
            or values.get("rpcallowip") != "127.0.0.1"):
        raise PreflightError("explicit IPv4 loopback-only RPC bind and allowlist required")
    user, password = values.get("rpcuser", ""), values.get("rpcpassword", "")
    if (not re.fullmatch(r"[!-~]{1,256}", user) or ":" in user
            or not re.fullmatch(r"[!-~]{1,256}", password)
            or "#" in user or "#" in password):
        raise PreflightError("unsupported or missing RPC credentials in lab config")
    return LabConfig(port, user, password)


def parse_rpc_json(raw):
    def unique_pairs(pairs):
        value = {}
        for key, item in pairs:
            if key in value:
                raise PreflightError("ambiguous RPC response")
            value[key] = item
        return value

    def invalid_constant(_value):
        raise PreflightError("invalid numeric RPC response")

    try:
        line = raw.decode("utf-8")
        depth = 0
        escaped = quoted = False
        for char in line:
            if quoted:
                if escaped:
                    escaped = False
                elif char == '\\':
                    escaped = True
                elif char == '"':
                    quoted = False
            elif char == '"':
                quoted = True
            elif char in '[{':
                depth += 1
                if depth > 32:
                    raise PreflightError("excessive RPC response nesting")
            elif char in ']}':
                depth -= 1
                if depth < 0:
                    raise PreflightError("invalid RPC response nesting")
        return json.loads(line, object_pairs_hook=unique_pairs,
                          parse_constant=invalid_constant)
    except (UnicodeError, json.JSONDecodeError, RecursionError):
        raise PreflightError("malformed RPC response") from None


def rpc_call(config, method):
    if method not in METHODS:
        raise PreflightError("RPC method is not in read-only allowlist")
    # Fixed loopback host, fixed path, no proxy, DNS override or redirects.
    # Credentials are inside the local request only, not arguments or output.
    ident = "primminer-lab-" + method
    auth = base64.b64encode((config.user + ":" + config.password).encode("ascii")).decode("ascii")
    body = json.dumps({"jsonrpc": "1.0", "id": ident,
                       "method": method, "params": list(METHODS[method])}).encode("ascii")
    conn = http.client.HTTPConnection("127.0.0.1", config.port, timeout=RPC_SOCKET_TIMEOUT)
    try:
        conn.request("POST", "/", body=body, headers={
            "Authorization": "Basic " + auth, "Content-Type": "application/json",
            "Connection": "close",
        })
        # HTTPConnection may detach a connection-close socket when returning
        # the response. Explicitly close the response even when rejecting an
        # HTTP error without reading its body; conn.close() alone is not enough.
        response = conn.getresponse()
        try:
            if response.status != 200:
                raise PreflightError(f"local RPC {method} returned HTTP {response.status}")
            raw = response.read(MAX_RPC_BYTES + 1)
        finally:
            response.close()
        if len(raw) > MAX_RPC_BYTES:
            raise PreflightError("oversized RPC response")
        result = parse_rpc_json(raw)
    except (OSError, http.client.HTTPException):
        raise PreflightError(f"local RPC {method} unavailable or timed out") from None
    finally:
        conn.close()
    if (not isinstance(result, dict) or result.get("id") != ident
            or "error" not in result or result["error"] is not None
            or "result" not in result):
        raise PreflightError(f"local RPC {method} did not return a valid result")
    return result["result"]


def height(value):
    if type(value) is not int or not 0 <= value <= 0x7fffffff:
        raise PreflightError("invalid height or peer count in RPC response")
    return value


def hash_value(value):
    if not isinstance(value, str) or not HASH_PATTERN.fullmatch(value):
        raise PreflightError("invalid block hash in RPC response")
    return value.lower()


def collect(config, expected_genesis=None):
    if expected_genesis is not None:
        expected_genesis = hash_value(expected_genesis)
    chain = rpc_call(config, "getblockchaininfo")
    if not isinstance(chain, dict) or chain.get("chain") != "test":
        raise PreflightError("RPC did not report the expected test chain")
    blocks, headers = height(chain.get("blocks")), height(chain.get("headers"))
    if type(chain.get("initialblockdownload")) is not bool:
        raise PreflightError("RPC initial-block-download flag unavailable or invalid")
    ibd = chain["initialblockdownload"]
    tip = hash_value(chain.get("bestblockhash"))
    general = rpc_call(config, "getinfo")
    if not isinstance(general, dict) or general.get("testnet") is not True:
        raise PreflightError("RPC getinfo did not confirm testnet")
    later_blocks = height(general.get("blocks"))
    net = rpc_call(config, "getnetworkinfo")
    if (not isinstance(net, dict) or type(net.get("protocolversion")) is not int
            or net["protocolversion"] != 70013
            or not isinstance(net.get("subversion"), str)
            or not net["subversion"].startswith("/Blockcore ZEEV:")
            or type(general.get("protocolversion")) is not int
            or general["protocolversion"] != 70013):
        raise PreflightError("RPC did not report the inspected ZEEV node identity")
    connections = height(net.get("connections", 0))
    genesis = hash_value(rpc_call(config, "getblockhash"))
    if expected_genesis is not None and genesis != expected_genesis:
        raise PreflightError("genesis hash disagrees with the expected testnet hash")

    reasons = []
    if ibd:
        reasons.append("node reports initial block download")
    if blocks != headers:
        reasons.append("consensus and header heights differ")
    if later_blocks != blocks:
        reasons.append("height changed during observation; recheck")
    if blocks == 0:
        reasons.append("genesis-only node")
    if not connections:
        reasons.append("no connected peers reported")
    return {
        "mode": "local node read-only sync preflight",
        "network": "self-reported ZEEV testnet",
        "genesis_hash": genesis,
        "expected_genesis_matched": True if expected_genesis is not None else None,
        "identity_independently_authenticated": False,
        "consensus_height": blocks,
        "header_height": headers,
        "later_consensus_height": later_blocks,
        "best_block_hash": tip,
        "initial_block_download": ibd,
        "connected_peers": connections,
        "synchronization_percent": round(100 * blocks / headers, 3) if 0 < headers and blocks <= headers else None,
        "sync_gate_passed": not reasons,
        "reasons": reasons,
        "mining_authorized": False,
        "wallet_accessed": False,
        "shares_submitted": 0,
    }


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--conf", type=Path, required=True, help="local private node config")
    parser.add_argument("--confirm-local-testnet", action="store_true", required=True,
                        help="explicitly confirm this is the operator's dedicated local testnet")
    parser.add_argument("--expected-genesis", help="optional independently obtained testnet genesis hash")
    args = parser.parse_args(argv)
    try:
        report = collect(load_config(args.conf), args.expected_genesis)
        print(json.dumps(report, indent=2))
        return 0 if report["sync_gate_passed"] else 3
    except PreflightError as exc:
        print("Lab node preflight blocked: " + str(exc), file=sys.stderr)
        return 1
    except Exception:
        # Unexpected errors must not print RPC credentials, raw messages or
        # config data, even if a server deliberately reflects them.
        print("Lab node preflight blocked: unexpected local diagnostic error", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
