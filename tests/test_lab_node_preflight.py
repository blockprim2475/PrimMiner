"""All RPC exchanges use a private loopback mock with synthetic credentials."""
import base64
import contextlib
from http.server import BaseHTTPRequestHandler, HTTPServer
import io
import json
import os
from pathlib import Path
import socketserver
import sys
import tempfile
import threading
import unittest
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import lab_node_preflight as preflight


GENESIS = "01" * 32
TIP = "ab" * 32
USER = "local-fixture-user"
PASSWORD = "fixture-secret-not-a-real-password"


class NumericLoopbackHTTPServer(HTTPServer):
    def server_bind(self):
        # HTTPServer.server_bind calls socket.getfqdn even for a numeric
        # loopback address. Avoid dependence on the runner's DNS resolver.
        socketserver.TCPServer.server_bind(self)
        self.server_name, self.server_port = self.server_address[:2]

    def get_request(self):
        conn, address = super().get_request()
        # The fixture must not leave a request handler blocking forever on
        # read/write when exercising truncated or oversized RPC responses.
        conn.settimeout(2)
        return conn, address


def results(blocks=100, headers=100, ibd=False, peers=1):
    return {
        "getblockchaininfo": {"chain": "test", "blocks": blocks, "headers": headers,
                              "initialblockdownload": ibd, "bestblockhash": TIP},
        "getinfo": {"testnet": True, "blocks": blocks, "protocolversion": 70013},
        "getnetworkinfo": {"connections": peers, "protocolversion": 70013,
                           "subversion": "/Blockcore ZEEV:2.0.0/"},
        "getblockhash": GENESIS,
    }


def make_config(path, port, extra="", replace=None):
    content = (f"testnet=1\nserver=1\nrpcbind=127.0.0.1\n"
               f"rpcallowip=127.0.0.1\nrpcport={port}\nrpcuser={USER}\n"
               f"rpcpassword={PASSWORD}\nconnect=127.0.0.1:4927\n" + extra)
    if replace:
        content = content.replace(*replace)
    path.write_text(content, encoding="utf-8")
    path.chmod(0o600)
    return path


@contextlib.contextmanager
def fixture(values=None, bad=None):
    if values is None:
        values = results()
    received, errors = [], []

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *_args):
            pass

        def do_POST(self):
            try:
                assert self.path == "/"
                expected = base64.b64encode(f"{USER}:{PASSWORD}".encode()).decode()
                assert self.headers["Authorization"] == "Basic " + expected
                req = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
                method = req["method"]
                received.append(method)
                assert req["jsonrpc"] == "1.0"
                assert req["params"] == ([0] if method == "getblockhash" else [])
                assert method in preflight.METHODS
                body = json.dumps({"id": req["id"], "error": None,
                                   "result": values[method]}).encode()
                code = 200
                if bad and len(received) == 1:
                    code, body = bad
                self.send_response(code)
                if code == 302:
                    # Should never be followed (not even to another local URL).
                    self.send_header("Location", "http://127.0.0.1:1/other")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
            except Exception as exc:
                errors.append(exc)

    with NumericLoopbackHTTPServer(("127.0.0.1", 0), Handler) as server:
        thread = threading.Thread(target=server.serve_forever, kwargs={"poll_interval": 0.01}, daemon=True)
        thread.start()
        try:
            yield server.server_port, received
        finally:
            server.shutdown()
            thread.join(5)
            if errors:
                raise AssertionError("mock RPC request failed") from errors[0]
            if thread.is_alive():
                raise AssertionError("mock server did not stop")


class PreflightTests(unittest.TestCase):
    def test_fixture_does_not_use_reverse_dns(self):
        with patch("socket.getfqdn", side_effect=AssertionError("unexpected reverse DNS")):
            with fixture() as (port, _):
                self.assertTrue(preflight.collect(preflight.LabConfig(port, USER, PASSWORD))["sync_gate_passed"])

    def test_http_response_is_closed_even_on_rejection(self):
        for status, body in ((401, b"unread error body"), (200, b"not json"),
                             (200, b" " * (preflight.MAX_RPC_BYTES + 1))):
            with self.subTest(status=status, body_size=len(body)), patch(
                "lab_node_preflight.http.client.HTTPConnection"
            ) as connect:
                response = Mock(status=status)
                response.read.return_value = body
                connect.return_value.getresponse.return_value = response
                with self.assertRaises(preflight.PreflightError):
                    preflight.rpc_call(preflight.LabConfig(31350, USER, PASSWORD), "getinfo")
                response.close.assert_called_once_with()
                connect.return_value.close.assert_called_once_with()
                if status != 200:
                    response.read.assert_not_called()

    def test_synced_and_secret_free(self):
        with fixture() as (port, methods):
            conf = preflight.LabConfig(port, USER, PASSWORD)
            report = preflight.collect(conf, GENESIS.upper())
            self.assertTrue(report["sync_gate_passed"])
            self.assertTrue(report["expected_genesis_matched"])
            self.assertFalse(report["identity_independently_authenticated"])
            self.assertFalse(report["mining_authorized"])
            self.assertFalse(report["wallet_accessed"])
            self.assertEqual(report["shares_submitted"], 0)
            self.assertEqual(methods, ["getblockchaininfo", "getinfo", "getnetworkinfo", "getblockhash"])
            self.assertNotIn(PASSWORD, repr(conf) + json.dumps(report))
            self.assertNotIn(USER, repr(conf) + json.dumps(report))

    def test_sync_blocks_gate(self):
        for sample in (results(3573, 176723, True), results(10, 11, False),
                       results(100, 100, True), results(peers=0), results(0, 0),
                       results(101, 100)):
            with self.subTest(sample=sample), fixture(sample) as (port, _):
                report = preflight.collect(preflight.LabConfig(port, USER, PASSWORD))
                self.assertFalse(report["sync_gate_passed"])
                self.assertTrue(report["reasons"])
                self.assertIsNone(report["expected_genesis_matched"])
                self.assertFalse(report["mining_authorized"])

    def test_height_changed_between_calls(self):
        sample = results()
        sample["getinfo"]["blocks"] += 1
        with fixture(sample) as (port, _):
            report = preflight.collect(preflight.LabConfig(port, USER, PASSWORD))
            self.assertFalse(report["sync_gate_passed"])
            self.assertTrue(any("height changed" in reason for reason in report["reasons"]))

    def test_wrong_network_and_genesis(self):
        for field, key, value, count in [
            ("getblockchaininfo", "chain", "main", 1),
            ("getinfo", "testnet", False, 2),
            ("getnetworkinfo", "subversion", "/Other:2.0.0/", 3),
            ("getnetworkinfo", "protocolversion", 70012, 3),
        ]:
            sample = results()
            sample[field][key] = value
            with self.subTest(field=field, key=key), fixture(sample) as (port, methods):
                with self.assertRaises(preflight.PreflightError):
                    preflight.collect(preflight.LabConfig(port, USER, PASSWORD))
                self.assertEqual(len(methods), count)
        with fixture() as (port, _):
            with self.assertRaisesRegex(preflight.PreflightError, "genesis hash disagrees"):
                preflight.collect(preflight.LabConfig(port, USER, PASSWORD), "22" * 32)

    def test_missing_and_malformed_fields(self):
        for field, key, value in [
            ("getblockchaininfo", "blocks", True),
            ("getblockchaininfo", "headers", "100"),
            ("getblockchaininfo", "initialblockdownload", "false"),
            ("getblockchaininfo", "bestblockhash", "not-hex"),
            ("getnetworkinfo", "connections", -1),
        ]:
            sample = results()
            sample[field][key] = value
            with self.subTest(field=field, key=key), fixture(sample) as (port, _):
                with self.assertRaises(preflight.PreflightError):
                    preflight.collect(preflight.LabConfig(port, USER, PASSWORD))
        sample = results()
        del sample["getnetworkinfo"]["connections"]
        with fixture(sample) as (port, _):
            self.assertFalse(preflight.collect(preflight.LabConfig(port, USER, PASSWORD))["sync_gate_passed"])

    def test_http_and_rpc_errors_fail_closed(self):
        bad_cases = [
            (302, b"redirect"),
            (401, PASSWORD.encode()),
            (200, b'{"id":"wrong","error":null,"result":{}}'),
            (200, b'{"id":"primminer-lab-getblockchaininfo","error":{"message":"'+PASSWORD.encode()+b'"},"result":null}'),
            (200, b'{"id":"a","id":"b","error":null,"result":null}'),
            (200, b'{"result":'+b'['*40+b'0'+b']'*40+b'}'),
            (200, b'{"result":NaN}'),
            (200, b"not json"),
            (200, b" " * (preflight.MAX_RPC_BYTES + 1)),
        ]
        for status, body in bad_cases:
            with self.subTest(status=status, body=body[:32]), fixture(bad=(status, body)) as (port, methods):
                with self.assertRaises(preflight.PreflightError) as cm:
                    preflight.collect(preflight.LabConfig(port, USER, PASSWORD))
                self.assertNotIn(PASSWORD, str(cm.exception))
                self.assertEqual(methods, ["getblockchaininfo"])

    def test_config_restricts_loopback_and_testnet(self):
        with tempfile.TemporaryDirectory() as directory:
            conf = Path(directory) / "zeev.conf"
            for replace in [
                ("testnet=1", "testnet=0"),
                ("server=1", "server=0"),
                ("rpcbind=127.0.0.1", "rpcbind=0.0.0.0"),
                ("rpcallowip=127.0.0.1", "rpcallowip=0.0.0.0/0"),
                ("rpcport=31350", "rpcport=65536"),
                ("rpcpassword=" + PASSWORD, "rpcpassword="),
            ]:
                make_config(conf, 31350, replace=replace)
                with self.subTest(replace=replace), self.assertRaises(preflight.PreflightError):
                    preflight.load_config(conf)
            for extra in ("rpcbind=0.0.0.0\n", "includeconf=another.conf\n", "regtest=1\n",
                          "[main]\n", "rpcallowip=127.0.0.1\n"):
                make_config(conf, 31350, extra=extra)
                with self.subTest(extra=extra), self.assertRaises(preflight.PreflightError):
                    preflight.load_config(conf)
            make_config(conf, 31350)
            self.assertEqual(preflight.load_config(conf).port, 31350)
            if os.name == "posix":
                conf.chmod(0o644)
                with self.assertRaisesRegex(preflight.PreflightError, "private"):
                    preflight.load_config(conf)

    def test_cli_codes_and_no_arbitrary_rpc(self):
        with patch("lab_node_preflight.http.client.HTTPConnection") as connect:
            for method in ("submitblock", "getblocktemplate", "stop", "walletpassphrase"):
                with self.assertRaises(preflight.PreflightError):
                    preflight.rpc_call(preflight.LabConfig(31350, USER, PASSWORD), method)
            connect.assert_not_called()
        for sample, exit_code in ((results(), 0), (results(3573, 176723, True), 3)):
            with tempfile.TemporaryDirectory() as directory, fixture(sample) as (port, _):
                path = make_config(Path(directory) / "zeev.conf", port)
                stdout, stderr = io.StringIO(), io.StringIO()
                with contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
                    actual = preflight.main(["--conf", str(path), "--confirm-local-testnet"])
                self.assertEqual(actual, exit_code)
                self.assertNotIn(PASSWORD, stdout.getvalue() + stderr.getvalue())
                self.assertEqual(json.loads(stdout.getvalue())["sync_gate_passed"], exit_code == 0)
        with tempfile.TemporaryDirectory() as directory, fixture(bad=(401, PASSWORD.encode())) as (port, _):
            path = make_config(Path(directory) / "zeev.conf", port)
            stdout, stderr = io.StringIO(), io.StringIO()
            with contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
                self.assertEqual(preflight.main(["--conf", str(path), "--confirm-local-testnet"]), 1)
            self.assertNotIn(PASSWORD, stdout.getvalue() + stderr.getvalue())


if __name__ == "__main__":
    unittest.main(verbosity=2)
