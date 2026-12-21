"""Deadline/cancellation and source-shaped MiningCore protocol tests.

Only connected socketpairs and deterministic synthetic scanner replies.
No physical GPU, testnet wallet, upstream process, or public listener.
"""
import json
import select
import socket
import subprocess
import sys
import threading
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from gpu_mock_pool import EXTRA1, EXTRA2, WORKER, DIFFICULTY, COUNT, fields
from gpu_pilot import NATIVE_SECONDS, SESSION_SECONDS, run_bounded
from stratum import Job, Session, share_target


BACKEND = "synthetic scanner reply (cancellation fixture only)"
NONCE = 39
DIGEST = "02f75e706007dcc0b56ca341c402dcd06d1d6ad31c537507b04c56679bdbd71a"
CONNECTION_ID = "fixture-connection"


def candidate_reply(raw, target, start, count, timeout):
    # Fixed known-answer fixture metadata, not a physical scan.
    assert raw == Job.parse(fields(2)).node_header(EXTRA1, EXTRA2, 0)
    assert target == share_target(DIFFICULTY, 1)
    assert start == 0 and count == COUNT and 0 < timeout <= NATIVE_SECONDS
    return dict(backend=BACKEND, start=0, attempted=COUNT,
                verified_digests=68, preflight_flags=51, verified_flags=COUNT,
                candidate_count=3, nonce=NONCE, digest=DIGEST)


def initialized(sock):
    session = Session(sock)
    # For cancellation-only tests, start after a synthetic authorization.
    session.extra1 = EXTRA1
    session.authorized = True
    session.difficulty = DIFFICULTY
    session.job = Job.parse(fields(2))
    return session


def run(session, scanner):
    return run_bounded(session, WORKER, scanner, limit=COUNT, batch=COUNT,
                       extra2=EXTRA2, backend=BACKEND)


def notify(method, params):
    # MiningCore JsonRpcRequest emits jsonrpc=2.0 and id=null.
    return {"jsonrpc": "2.0", "method": method, "params": params, "id": None}


class CancellationTests(unittest.TestCase):
    def no_submit(self, result, attempted=0, batches=0):
        self.assertIs(result["submitted"], False)
        self.assertIsNone(result["accepted"])
        self.assertEqual(result["acknowledgement"], "not submitted")
        self.assertEqual(result["automatic_retries"], 0)
        self.assertEqual(result["attempted"], attempted)
        self.assertEqual(result["batches"], batches)

    def assert_no_bytes(self, peer):
        self.assertEqual(select.select([peer], [], [], 0)[0], [])

    def test_native_timeout_and_keyboard_cancel_do_not_count_incomplete_scan(self):
        for error in (subprocess.TimeoutExpired(["synthetic"], 1), KeyboardInterrupt()):
            a, b = socket.socketpair()
            with self.subTest(error=type(error).__name__), a, b:
                session = initialized(a)
                scanner = Mock(side_effect=error)
                result = run(session, scanner)
                self.no_submit(result)
                self.assert_no_bytes(b)
                scanner.assert_called_once()
                expected = "timed out" if isinstance(error, subprocess.TimeoutExpired) else "cancelled"
                self.assertIn(expected, result["reason"])

    def test_job_wait_and_notification_interrupt_do_not_submit(self):
        for operation, error in (("wait_job", TimeoutError()),
                                 ("wait_job", KeyboardInterrupt()),
                                 ("drain_notifications", TimeoutError()),
                                 ("drain_notifications", KeyboardInterrupt())):
            a, b = socket.socketpair()
            with self.subTest(operation=operation, error=type(error).__name__), a, b:
                session = initialized(a)
                scanner = Mock(side_effect=AssertionError("unexpected native call"))
                with patch.object(session, operation, side_effect=error):
                    result = run(session, scanner)
                self.no_submit(result)
                self.assert_no_bytes(b)
                scanner.assert_not_called()

    def test_overdue_verified_batch_stops_before_next_notification_wait(self):
        a, b = socket.socketpair()
        with a, b:
            session = initialized(a)
            clock = [100.0]

            def late(*args):
                reply = candidate_reply(*args)
                clock[0] += SESSION_SECONDS
                return reply

            with patch("gpu_pilot.time.monotonic", side_effect=lambda: clock[0]), \
                    patch.object(session, "drain_notifications", wraps=session.drain_notifications) as drain:
                result = run(session, late)
            self.no_submit(result, attempted=COUNT, batches=1)
            self.assertIn("deadline", result["reason"])
            self.assertEqual(drain.call_count, 1)
            self.assert_no_bytes(b)

    def test_native_timeout_is_capped_by_remaining_session_budget(self):
        a, b = socket.socketpair()
        with a, b:
            session = initialized(a)
            clock = [100.0]

            def drain(_deadline):
                clock[0] += SESSION_SECONDS - 1

            def scanner(_raw, _target, _start, _count, timeout):
                self.assertEqual(timeout, 1)
                raise subprocess.TimeoutExpired(["synthetic"], timeout)

            with patch("gpu_pilot.time.monotonic", side_effect=lambda: clock[0]), \
                    patch.object(session, "drain_notifications", side_effect=drain):
                result = run(session, scanner)
            self.no_submit(result)
            self.assertIn("native scan timed out", result["reason"])
            self.assert_no_bytes(b)

    def test_verified_batch_then_cancel_before_submit(self):
        for error in (TimeoutError(), KeyboardInterrupt()):
            for completed_drains in (1, 2):
                a, b = socket.socketpair()
                with self.subTest(error=type(error).__name__, drains=completed_drains), a, b:
                    session = initialized(a)
                    with patch.object(session, "drain_notifications",
                                      side_effect=[None] * completed_drains + [error]):
                        result = run(session, candidate_reply)
                    self.no_submit(result, attempted=COUNT, batches=1)
                    self.assert_no_bytes(b)

    def test_timeout_or_cancel_after_actual_send_is_unknown_never_retried(self):
        # Source can drop an aged submit without responding. Model timeout
        # immediately after the client actually sends, and separately Ctrl-C.
        for error in (TimeoutError(), KeyboardInterrupt()):
            a, b = socket.socketpair()
            with self.subTest(error=type(error).__name__), a, b:
                session = initialized(a)
                with patch.object(session, "receive", side_effect=error):
                    result = run(session, candidate_reply)
                self.assertIs(result["submitted"], True)
                self.assertIsNone(result["accepted"])
                self.assertEqual(result["acknowledgement"], "unknown")
                self.assertEqual(result["automatic_retries"], 0)
                self.assertEqual(result["attempted"], COUNT)
                b.settimeout(2)
                raw = b""
                while b"\n" not in raw and len(raw) < 4096:
                    chunk = b.recv(4096 - len(raw))
                    self.assertTrue(chunk)
                    raw += chunk
                self.assertEqual(raw.count(b"\n"), 1)
                self.assertTrue(raw.endswith(b"\n"))
                request = json.loads(raw)
                self.assertEqual(request["method"], "mining.submit")
                self.assertEqual(request["params"], [WORKER, "mock-b", "00000000",
                                                    "6553f101", "00000027"])
                self.assert_no_bytes(b)

    def source_exchange(self, outcome):
        a, b = socket.socketpair()
        messages, errors = [], []

        def server():
            try:
                b.settimeout(5)
                with b.makefile("rwb") as wire:
                    def request(method):
                        raw = wire.readline(4096)
                        msg = json.loads(raw)
                        self.assertEqual(msg["method"], method)
                        self.assertIs(type(msg["id"]), int)
                        messages.append(msg)
                        return msg

                    def send(message):
                        wire.write((json.dumps(message) + "\n").encode())
                        wire.flush()

                    sub = request("mining.subscribe")
                    self.assertEqual(len(sub["params"]), 1)
                    # Actual upstream JsonRpcResponse omits null error fields.
                    send({"result": [[["mining.set_difficulty", CONNECTION_ID],
                                      ["mining.notify", CONNECTION_ID]], EXTRA1.hex(), 4],
                          "id": sub["id"]})
                    send(notify("mining.set_difficulty", [DIFFICULTY]))
                    send(notify("mining.notify", fields(2)))
                    auth = request("mining.authorize")
                    self.assertEqual(auth["params"], [WORKER, ""])
                    send({"result": True, "id": auth["id"]})

                    submit = request("mining.submit")
                    self.assertEqual(submit["params"], [WORKER, "mock-b", "00000000",
                                                        "6553f101", "00000027"])
                    ident = submit["id"]
                    if outcome == "accepted":
                        # A new-job notification can race the acknowledgement.
                        # Do not infer rejection or resend an already sent share.
                        send(notify("mining.notify", fields(1)))
                        send({"result": True, "id": ident})
                    elif outcome == "false":
                        send({"result": False, "id": ident})
                    elif outcome.startswith("upstream-error-"):
                        # ZEEVPool.OnRequestAsync catch: result=false and
                        # JsonRpcError object; not the generic Bitcoin error array.
                        send({"result": False, "error": {"code": int(outcome.split("-")[-1]),
                              "message": "synthetic Stratum error", "data": None}, "id": ident})
                    elif outcome == "missing":
                        send({"id": ident})
                    elif outcome == "wrong-id":
                        send({"result": True, "id": ident + 1})
                    elif outcome == "disconnect":
                        b.shutdown(socket.SHUT_WR)
                    elif outcome == "nonboolean":
                        send({"result": "true", "id": ident})
                    else:
                        raise AssertionError("unknown synthetic outcome")
                    # Any second request is a test failure, not a retry.
                    self.assertEqual(wire.read(1), b"")
            except Exception as exc:
                errors.append(exc)

        with a, b:
            thread = threading.Thread(target=server, daemon=True)
            thread.start()
            session = Session(a)
            try:
                session.subscribe()
                session.authorize(WORKER)
                result = run(session, candidate_reply)
            finally:
                session.close()
                try:
                    a.shutdown(socket.SHUT_RDWR)
                except OSError:
                    pass
                thread.join(6)
                self.assertFalse(thread.is_alive(), "fixture handler failed to stop")
        self.assertEqual(errors, [])
        self.assertEqual([m["method"] for m in messages],
                         ["mining.subscribe", "mining.authorize", "mining.submit"])
        self.assertEqual(result["attempted"], COUNT)
        self.assertEqual(result["automatic_retries"], 0)
        self.assertIs(result["submitted"], True)
        return result

    def test_source_shaped_handshake_and_acknowledgements(self):
        for outcome, ack, accepted in (
            ("accepted", "accepted", True), ("false", "rejected", False),
            *(("upstream-error-" + str(code), "unknown", None) for code in range(20, 26)),
            ("missing", "unknown", None),
            ("wrong-id", "unknown", None), ("disconnect", "unknown", None),
            ("nonboolean", "unknown", None),
        ):
            with self.subTest(outcome=outcome):
                result = self.source_exchange(outcome)
                self.assertEqual(result["acknowledgement"], ack)
                self.assertIs(result["accepted"], accepted)


if __name__ == "__main__":
    unittest.main(verbosity=2)
