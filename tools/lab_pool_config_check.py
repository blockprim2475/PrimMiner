#!/usr/bin/env python3
"""Offline policy check for a disabled, single-host MiningCore staging draft.

This is deliberately stricter than the upstream configuration schema. It is
NOT a general MiningCore validator, network test, launch command, or mining
authorization. No connection, process launch, credential transmission or
logging, or config writes.
"""
import argparse
import json
import os
from pathlib import Path
import re
import stat
import sys

from testnet_pilot import valid_worker


UPSTREAM_COMMIT = "084aec5e6b9688fda191d10061481f5188715ee2"
MAX_CONFIG_BYTES = 65536
MAX_JSON_DEPTH = 16
LOOPBACK = "127.0.0.1"
LAB_NAME = "primminer-private-lab"


class PolicyError(ValueError):
    """Fixed policy messages only; never interpolate input or raw exceptions."""


def require(condition, message):
    if not condition:
        raise PolicyError(message)


def exact_object(value, keys, label):
    require(isinstance(value, dict) and set(value) == set(keys),
            label + ": missing or unsupported settings")
    return value


def parse_config(raw):
    require(len(raw) <= MAX_CONFIG_BYTES, "configuration exceeds size limit")

    def unique_pairs(pairs):
        result = {}
        for key, value in pairs:
            require(key not in result, "duplicate JSON property")
            result[key] = value
        return result

    def invalid_constant(_):
        raise PolicyError("non-finite JSON number")

    try:
        text = raw.decode("utf-8")
        # Bound nesting before invoking the JSON decoder.
        depth = 0
        quoted = escaped = False
        for char in text:
            if quoted:
                if escaped:
                    escaped = False
                elif char == "\\":
                    escaped = True
                elif char == '"':
                    quoted = False
            elif char == '"':
                quoted = True
            elif char in "[{":
                depth += 1
                require(depth <= MAX_JSON_DEPTH, "configuration nesting exceeds limit")
            elif char in "]}":
                depth -= 1
                require(depth >= 0, "invalid JSON nesting")
        return json.loads(text, object_pairs_hook=unique_pairs,
                          parse_constant=invalid_constant)
    except PolicyError:
        raise
    except (ValueError, UnicodeError, RecursionError):
        raise PolicyError("invalid UTF-8 JSON configuration") from None


def load_config(path):
    flags = (os.O_RDONLY | getattr(os, "O_NONBLOCK", 0) |
             getattr(os, "O_NOFOLLOW", 0) | getattr(os, "O_BINARY", 0))
    try:
        fd = os.open(path, flags)
        with os.fdopen(fd, "rb") as source:
            info = os.fstat(source.fileno())
            require(stat.S_ISREG(info.st_mode), "configuration must be a regular file")
            require(info.st_size <= MAX_CONFIG_BYTES, "configuration exceeds size limit")
            if os.name == "posix":
                require(info.st_uid == os.getuid() and not info.st_mode & 0o077,
                        "configuration must be owned by current user and private (chmod 600)")
            raw = source.read(MAX_CONFIG_BYTES + 1)
    except OSError:
        raise PolicyError("cannot read private configuration") from None
    return parse_config(raw)


def disabled(value, label):
    section = exact_object(value, ("enabled",), label)
    require(section["enabled"] is False, label + ": must be explicitly disabled")


def port(value, label):
    require(type(value) is int and 1024 <= value <= 65535,
            label + ": expected an unprivileged integer port (1024..65535)")
    return value


def credentials(value, label):
    # Pinned upstream constructs a PostgreSQL connection string by
    # interpolation. Disallow separators, quoting, spaces and controls;
    # the restricted alphabet is also suitable for local RPC Basic auth.
    require(isinstance(value["user"], str)
            and re.fullmatch(r"[A-Za-z0-9_-]{1,63}", value["user"]) is not None,
            label + ": unsupported or missing local username")
    require(isinstance(value["password"], str)
            and re.fullmatch(r"[A-Za-z0-9_-]{16,128}", value["password"]) is not None,
            label + ": expected a 16..128 character local password in restricted alphabet")


def check(config):
    root = exact_object(config, (
        "clusterName", "logging", "api", "notifications", "paymentProcessing",
        "persistence", "pools",
    ), "cluster")
    require(root["clusterName"] == LAB_NAME, "cluster: expected private lab name")
    logging = exact_object(root["logging"], ("level", "enableConsoleLog"), "logging")
    # Program.ConfigurePostgres emits its constructed connection string at
    # Debug. This check reduces that exposure; it cannot audit log sinks.
    require(logging["level"] == "Info" and logging["enableConsoleLog"] is True,
            "logging: use Info console logging only; no Debug or Trace")
    disabled(root["api"], "API")
    disabled(root["notifications"], "notifications")
    disabled(root["paymentProcessing"], "cluster payments")

    persistence = exact_object(root["persistence"], ("postgres",), "persistence")
    pg = exact_object(persistence["postgres"],
                      ("host", "port", "database", "user", "password", "tls"),
                      "PostgreSQL")
    require(pg["host"] == LOOPBACK and pg["tls"] is False,
            "PostgreSQL: explicit IPv4 loopback host and local-only transport required")
    pg_port = port(pg["port"], "PostgreSQL")
    require(isinstance(pg["database"], str)
            and re.fullmatch(r"[A-Za-z0-9_]{1,63}", pg["database"]) is not None,
            "PostgreSQL: unsupported or missing database name")
    credentials(pg, "PostgreSQL")

    require(isinstance(root["pools"], list) and len(root["pools"]) == 1,
            "cluster: exactly one staging pool required")
    pool = exact_object(root["pools"][0], (
        "id", "coin", "enabled", "enableInternalStratum", "address",
        "ports", "daemons", "paymentProcessing",
    ), "pool")
    require(pool["id"] == LAB_NAME and pool["coin"] == "zeevcoin",
            "pool: expected private lab id and pinned zeevcoin template")
    require(pool["enabled"] is False and pool["enableInternalStratum"] is False,
            "pool: both pool and internal Stratum must remain disabled")
    disabled(pool["paymentProcessing"], "pool payments")
    address = pool["address"]
    require(isinstance(address, str) and "." not in address and not address.startswith("zv1")
            and valid_worker(address),
            "pool: checksummed testnet Base58 public address required; no worker suffix or shared witness prefix")

    ports = pool["ports"]
    require(isinstance(ports, dict) and len(ports) == 1,
            "pool: exactly one staged Stratum port required")
    key, endpoint = next(iter(ports.items()))
    require(isinstance(key, str) and re.fullmatch(r"[1-9][0-9]{0,4}", key) is not None,
            "Stratum: expected canonical decimal port key")
    stratum_port = port(int(key), "Stratum")
    endpoint = exact_object(endpoint, ("listenAddress", "difficulty", "tls", "tlsAuto"),
                            "Stratum")
    require(endpoint["listenAddress"] == LOOPBACK
            and endpoint["tls"] is False and endpoint["tlsAuto"] is False,
            "Stratum: explicit IPv4 loopback and plain local transport required")
    # This value is a staging placeholder, not a live share target. It
    # must be reviewed before any future supervised activation.
    require(type(endpoint["difficulty"]) in (int, float) and endpoint["difficulty"] == 1,
            "Stratum: fixed difficulty 1 staging placeholder required")

    require(isinstance(pool["daemons"], list) and len(pool["daemons"]) == 1,
            "pool: exactly one staged local RPC daemon required")
    rpc = exact_object(pool["daemons"][0], ("host", "port", "user", "password", "ssl", "http2"),
                       "daemon")
    require(rpc["host"] == LOOPBACK and rpc["ssl"] is False and rpc["http2"] is False,
            "daemon: explicit IPv4 loopback HTTP RPC required, without proxy")
    rpc_port = port(rpc["port"], "daemon")
    credentials(rpc, "daemon")
    require(rpc["password"] != pg["password"], "database and RPC passwords must differ")
    require(len({pg_port, stratum_port, rpc_port}) == 3,
            "database, Stratum and daemon ports must be distinct")

    return {
        "mode": "offline private MiningCore staging policy",
        "upstream_commit": UPSTREAM_COMMIT,
        "staging_policy_passed": True,
        "pool_enabled": False,
        "internal_stratum_enabled": False,
        "payments_enabled": False,
        "api_enabled": False,
        "notifications_enabled": False,
        "public_address_format_only": True,
        "network_identity_authenticated": False,
        "runtime_tested": False,
        "network_connections_made": 0,
        "shares_submitted": 0,
        "launch_authorized": False,
    }


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--config", type=Path, required=True,
                        help="local private disabled staging JSON file")
    args = parser.parse_args(argv)
    try:
        report = check(load_config(args.config))
        print(json.dumps(report, indent=2))
        return 0
    except PolicyError as exc:
        print("Staging policy blocked: " + str(exc), file=sys.stderr)
        return 1
    except Exception:
        print("Staging policy blocked: unexpected local validation error", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
