"""Synthetic offline fixtures only; no pool, real credentials or node access."""
import contextlib
import copy
import hashlib
import io
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import lab_pool_config_check as policy


RPC_PASSWORD = "fixture-rpc-secret-never-use"
DB_PASSWORD = "fixture-db-secret-never-use"


def fixture_address(version=66):
    # Fixed artificial hash, no key or spendable wallet generated.
    body = bytes([version]) + bytes(range(20))
    checksum = hashlib.sha3_256(hashlib.sha3_256(body).digest()).digest()[:4]
    number = int.from_bytes(body + checksum, "big")
    alphabet = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz"
    encoded = ""
    while number:
        number, remainder = divmod(number, 58)
        encoded = alphabet[remainder] + encoded
    return encoded


def fixture_config():
    return {
        "clusterName": policy.LAB_NAME,
        "logging": {"level": "Info", "enableConsoleLog": True},
        "api": {"enabled": False},
        "notifications": {"enabled": False},
        "paymentProcessing": {"enabled": False},
        "persistence": {"postgres": {
            "host": "127.0.0.1", "port": 5432, "database": "primminer_fixture",
            "user": "fixture_db", "password": DB_PASSWORD, "tls": False,
        }},
        "pools": [{
            "id": policy.LAB_NAME, "coin": "zeevcoin",
            "enabled": False, "enableInternalStratum": False,
            "address": fixture_address(),
            "ports": {"13037": {
                "listenAddress": "127.0.0.1", "difficulty": 1,
                "tls": False, "tlsAuto": False,
            }},
            "daemons": [{
                "host": "127.0.0.1", "port": 31350, "user": "fixture_rpc",
                "password": RPC_PASSWORD, "ssl": False, "http2": False,
            }],
            "paymentProcessing": {"enabled": False},
        }],
    }


def altered(path, value=None, remove=False):
    result = fixture_config()
    obj = result
    for key in path[:-1]:
        obj = obj[key]
    if remove:
        del obj[path[-1]]
    else:
        obj[path[-1]] = value
    return result


def private_file(path, raw):
    path.write_bytes(raw)
    path.chmod(0o600)
    return path


class PoolConfigPolicyTests(unittest.TestCase):
    def test_valid_staging_profile_is_inert_and_secret_free(self):
        with patch("socket.create_connection", side_effect=AssertionError("network access")) as network, \
                patch("socket.socket", side_effect=AssertionError("socket creation")) as socket, \
                patch("subprocess.Popen", side_effect=AssertionError("process launch")) as process:
            for version in (66, 127):
                draft = fixture_config()
                draft["pools"][0]["address"] = fixture_address(version)
                original = copy.deepcopy(draft)
                report = policy.check(policy.parse_config(json.dumps(draft).encode()))
                self.assertEqual(draft, original)
                self.assertTrue(report["staging_policy_passed"])
                for flag in ("pool_enabled", "internal_stratum_enabled", "payments_enabled",
                             "api_enabled", "notifications_enabled", "launch_authorized",
                             "network_identity_authenticated", "runtime_tested"):
                    self.assertIs(report[flag], False)
                self.assertEqual(report["network_connections_made"], 0)
                self.assertEqual(report["shares_submitted"], 0)
                output = json.dumps(report)
                for secret in (RPC_PASSWORD, DB_PASSWORD, draft["pools"][0]["address"],
                               "fixture_db", "fixture_rpc"):
                    self.assertNotIn(secret, output)
            network.assert_not_called()
            socket.assert_not_called()
            process.assert_not_called()

    def test_activation_and_payment_guards(self):
        for path in (("api", "enabled"), ("notifications", "enabled"),
                     ("paymentProcessing", "enabled"), ("pools", 0, "enabled"),
                     ("pools", 0, "enableInternalStratum"),
                     ("pools", 0, "paymentProcessing", "enabled")):
            for value in (True, 0, "false", None):
                with self.subTest(path=path, value=value), self.assertRaises(policy.PolicyError):
                    policy.check(altered(path, value))
            with self.subTest(path=path, missing=True), self.assertRaises(policy.PolicyError):
                policy.check(altered(path, remove=True))

    def test_external_endpoints_and_transport_rejected(self):
        for path in (("persistence", "postgres", "host"),
                     ("pools", 0, "ports", "13037", "listenAddress"),
                     ("pools", 0, "daemons", 0, "host")):
            for host in ("0.0.0.0", "*", "localhost", "::1", "127.0.0.2",
                         "127.0.0.1:1234", "192.0.2.1", "example.invalid", None):
                with self.subTest(path=path, host=host), self.assertRaises(policy.PolicyError):
                    policy.check(altered(path, host))
        for path in (("persistence", "postgres", "tls"),
                     ("pools", 0, "ports", "13037", "tls"),
                     ("pools", 0, "ports", "13037", "tlsAuto"),
                     ("pools", 0, "daemons", 0, "ssl"),
                     ("pools", 0, "daemons", 0, "http2")):
            with self.subTest(path=path), self.assertRaises(policy.PolicyError):
                policy.check(altered(path, True))

    def test_unknown_extensions_and_override_keys_rejected(self):
        for path in (("shareRelay",), ("shareRelays",), ("coinTemplates",),
                     ("nicehash",), ("shareRecoveryFile",),
                     ("api", "Enabled"), ("api", "port"),
                     ("notifications", "email"), ("logging", "logFile"),
                     ("pools", 0, "rewardRecipients"),
                     ("pools", 0, "paymentProcessing", "payoutSchemeConfig"),
                     ("pools", 0, "ports", "13037", "varDiff"),
                     ("pools", 0, "ports", "13037", "tcpProxyProtocol"),
                     ("pools", 0, "daemons", 0, "httpPath"),
                     ("pools", 0, "daemons", 0, "zmqBlockNotifySocket"),
                     ("persistence", "postgres", "tlsNoValidate"),
                     ("pools", 0, "unexpectedExtension")):
            with self.subTest(path=path), self.assertRaises(policy.PolicyError):
                policy.check(altered(path, None))

    def test_ports_counts_and_difficulty(self):
        draft = fixture_config()
        for path, value in (
            (("pools",), []),
            (("pools",), draft["pools"] * 2),
            (("pools", 0, "daemons"), []),
            (("pools", 0, "daemons"), draft["pools"][0]["daemons"] * 2),
            (("pools", 0, "ports"), {}),
            (("pools", 0, "ports"), {"13037": {}, "13038": {}}),
            (("pools", 0, "ports"), {"013037": draft["pools"][0]["ports"]["13037"]}),
            (("pools", 0, "ports"), {"65536": draft["pools"][0]["ports"]["13037"]}),
            (("pools", 0, "daemons", 0, "port"), 5432),
            (("pools", 0, "daemons", 0, "port"), 13037),
            (("persistence", "postgres", "port"), 80),
            (("persistence", "postgres", "port"), True),
            (("persistence", "postgres", "port"), "5432"),
            (("pools", 0, "daemons", 0, "port"), 65536),
        ):
            with self.subTest(path=path, value=value), self.assertRaises(policy.PolicyError):
                policy.check(altered(path, value))
        for value in (True, 0, -1, 0.01, 2, "1", None, float("inf"), float("nan")):
            with self.subTest(difficulty=value), self.assertRaises(policy.PolicyError):
                policy.check(altered(("pools", 0, "ports", "13037", "difficulty"), value))

    def test_addresses_and_coin_identity(self):
        address = fixture_address()
        bad_checksum = address[:-1] + ("1" if address[-1] != "1" else "2")
        for value in (fixture_address(1), bad_checksum, address + ".worker",
                      "zv1qqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqq", "", None):
            with self.subTest(address=value), self.assertRaises(policy.PolicyError):
                policy.check(altered(("pools", 0, "address"), value))
        for value in ("bitcoin", "ZEEV", "ZEEVCOIN", None):
            with self.subTest(coin=value), self.assertRaises(policy.PolicyError):
                policy.check(altered(("pools", 0, "coin"), value))

    def test_logging_and_credential_injection(self):
        for level in ("Debug", "Trace", "debug", None):
            with self.subTest(level=level), self.assertRaises(policy.PolicyError):
                policy.check(altered(("logging", "level"), level))
        for field in ("database", "user", "password"):
            for value in ("bad;Host=example.invalid", "bad'quote", "bad\"quote",
                          "bad\nline", "", None):
                with self.subTest(field=field, value=value), self.assertRaises(policy.PolicyError) as cm:
                    policy.check(altered(("persistence", "postgres", field), value))
                if value:
                    self.assertNotIn(value, str(cm.exception))
        for value in ("short", "bad:rpc:password", "bad;rpc;password", RPC_PASSWORD):
            with self.subTest(password=value), self.assertRaises(policy.PolicyError):
                policy.check(altered(("persistence", "postgres", "password"), value))

    def test_json_parser_bounds_and_ambiguity(self):
        for raw in (b'{"api":{},"api":{}}', b'{"x":{"a":1,"a":2}}',
                    b'{"a":1,"\\u0061":2}',
                    b'{"x":NaN}', b'{"x":Infinity}', b'{"x":-Infinity}',
                    b'[' * 17 + b'0' + b']' * 17, b'}',
                    b'\xff', b'{"x":1} garbage', b' ' * (policy.MAX_CONFIG_BYTES + 1)):
            with self.subTest(raw=raw[:16]), self.assertRaises(policy.PolicyError):
                policy.parse_config(raw)
        parsed = policy.parse_config(b'{"ignored":"escaped \\" bracket [ and { "}')
        self.assertIn("[ and {", parsed["ignored"])

    def test_cli_read_only_and_sanitized_errors(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "draft.json"
            raw = json.dumps(fixture_config()).encode()
            private_file(path, raw)
            for contents, code in (
                (raw, 0),
                (b'{"unknown-' + RPC_PASSWORD.encode() + b'":1}', 1),
                (b'{"malformed":"' + DB_PASSWORD.encode(), 1),
                (json.dumps(altered(("pools", 0, "enabled"), True)).encode(), 1),
            ):
                private_file(path, contents)
                out, err = io.StringIO(), io.StringIO()
                with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
                    self.assertEqual(policy.main(["--config", str(path)]), code)
                self.assertEqual(path.read_bytes(), contents)
                output = out.getvalue() + err.getvalue()
                for secret in (RPC_PASSWORD, DB_PASSWORD, str(path)):
                    self.assertNotIn(secret, output)
                if code == 0:
                    self.assertTrue(json.loads(out.getvalue())["staging_policy_passed"])
                else:
                    self.assertEqual(out.getvalue(), "")

    def test_private_file_checks(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "draft.json"
            private_file(path, b" " * (policy.MAX_CONFIG_BYTES + 1))
            with self.assertRaises(policy.PolicyError):
                policy.load_config(path)
            with self.assertRaises(policy.PolicyError):
                policy.load_config(Path(directory))
            with self.assertRaises(policy.PolicyError):
                policy.load_config(path.with_name("absent.json"))
            if os.name == "posix":
                private_file(path, json.dumps(fixture_config()).encode())
                path.chmod(0o644)
                with self.assertRaisesRegex(policy.PolicyError, "private"):
                    policy.load_config(path)
                path.chmod(0o600)
                if hasattr(os, "O_NOFOLLOW"):
                    link = path.with_name("link.json")
                    link.symlink_to(path)
                    with self.assertRaises(policy.PolicyError):
                        policy.load_config(link)
                if hasattr(os, "mkfifo") and hasattr(os, "O_NONBLOCK"):
                    fifo = path.with_name("pipe")
                    os.mkfifo(fifo, 0o600)
                    with self.assertRaises(policy.PolicyError):
                        policy.load_config(fifo)


if __name__ == "__main__":
    unittest.main(verbosity=2)
