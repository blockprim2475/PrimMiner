"""Bounded Zeevcoin Stratum reference client; no automatic network access.
Pool behavior modeled from Miningcore 084aec5e6b9688fda191d10061481f5188715ee2.
"""
import hashlib
import os
import sys
import json
import math
import re
import socket
import select
import ssl
import struct
import subprocess
import time
from dataclasses import dataclass
from fractions import Fraction

DIFF1 = int('00ffff0000000000000000000000000000000000000000000000000000', 16)
MAX256 = (1 << 256) - 1
MAX_LINE = 65536
ZERO = bytes(32)


def hx(value, size):
    if not isinstance(value, str) or len(value) != size * 2 or not re.fullmatch(r'[0-9a-fA-F]*', value):
        raise ValueError(f'expected {size} bytes of hex')
    return bytes.fromhex(value)


def b2(data, length=32):
    return hashlib.blake2b(data, digest_size=length).digest()


def share_digest(work):
    if len(work) != 256:
        raise ValueError('work must be 256 bytes')
    pad = bytes(a ^ b for a, b in zip(work[32:64], work[64:96]))
    pre = work[:128]
    return b2(b2(pre, 64) + pad + hashlib.sha3_256(pre + pad[:8]).digest())


def compact_target(bits):
    exponent, mantissa = bits >> 24, bits & 0x7fffff
    if bits & 0x800000 or mantissa == 0:
        raise ValueError('invalid compact target')
    result = mantissa >> (8 * (3-exponent)) if exponent <= 3 else mantissa << (8 * (exponent-3))
    if not 0 < result <= MAX256:
        raise ValueError('target out of range')
    return result


def share_target(difficulty, multiplier):
    # Strict threshold: does not rely on server's 1% tolerance or prior difficulty.
    try:
        valid = (type(difficulty) in (int, float) and type(multiplier) in (int, float)
                 and math.isfinite(difficulty) and math.isfinite(multiplier)
                 and difficulty > 0 and multiplier > 0)
    except OverflowError:
        valid = False
    if not valid:
        raise ValueError('invalid difficulty or multiplier')
    return min(MAX256, int(DIFF1 * Fraction(str(multiplier)) / Fraction(str(difficulty))))


def strict_json(line):
    """Reject ambiguous duplicate object members and non-JSON constants."""
    # Bound parser nesting before parsing, independently of Python's recursion
    # settings. Brackets in strings (including escaped quotes) do not count.
    if isinstance(line, bytes):
        line = line.decode('utf-8')
    depth = 0
    in_string = escaped = False
    for char in line:
        if in_string:
            if escaped:
                escaped = False
            elif char == '\\':
                escaped = True
            elif char == '"':
                in_string = False
        elif char == '"':
            in_string = True
        elif char in '[{':
            depth += 1
            if depth > 32:
                raise ValueError('excessive JSON nesting')
        elif char in ']}':
            depth -= 1
            if depth < 0:
                raise ValueError('invalid JSON nesting')

    def unique_pairs(pairs):
        result = {}
        for key, value in pairs:
            if key in result:
                raise ValueError('duplicate JSON member')
            result[key] = value
        return result

    def invalid_constant(_value):
        raise ValueError('nonfinite JSON constant')

    def finite_float(value):
        number = float(value)
        if not math.isfinite(number):
            raise ValueError('nonfinite JSON number')
        return number

    try:
        return json.loads(line, object_pairs_hook=unique_pairs,
                          parse_constant=invalid_constant, parse_float=finite_float)
    except RecursionError as exc:
        raise ValueError('excessive JSON nesting') from exc


def native_scan_json(output, max_length=4096):
    """Apply the same strict parser to a bounded local native scan reply."""
    if len(output) > max_length:
        raise ValueError('oversized native scan response')
    result = strict_json(output)
    if not isinstance(result, dict):
        raise ValueError('invalid native scan response')
    return result


def run_core(args, **kwargs):
    # PyInstaller's Windows DLL directory can leak into native subprocesses.
    # Single-threaded pilot: temporarily restore the normal search order.
    if getattr(sys,'frozen',False) and sys.platform=='win32':
        import ctypes
        f=ctypes.windll.kernel32.SetDllDirectoryW
        if not f(None):
            raise OSError('cannot reset child DLL search directory')
        try:
            return subprocess.run(args, **kwargs)
        finally:
            if not f(sys._MEIPASS):
                raise OSError('cannot restore diagnostic DLL search directory')
    if getattr(sys,'frozen',False) and sys.platform.startswith('linux'):
        env=os.environ.copy()
        if 'LD_LIBRARY_PATH_ORIG' in env:
            env['LD_LIBRARY_PATH']=env['LD_LIBRARY_PATH_ORIG']
        else:
            env.pop('LD_LIBRARY_PATH',None)
        kwargs['env']=env
    return subprocess.run(args, **kwargs)


@dataclass(frozen=True)
class Job:
    job_id: str
    previous: bytes
    merkle: bytes
    witness: bytes
    version: int
    bits: int
    ntime: int

    @classmethod
    def parse(cls, fields):
        if not isinstance(fields, list) or len(fields) != 9:
            raise ValueError('expected nine job fields')
        jid, prev, merkle, witness, tree, reserved, ver, bits, ntime = fields
        if not isinstance(jid, str) or not jid or len(jid) > 128:
            raise ValueError('invalid job id')
        # Current upstream SerializeHeader hardcodes both roots to zero.
        # Refuse nonzero or null notifications rather than silently disagree.
        if hx(tree, 32) != ZERO or hx(reserved, 32) != ZERO:
            raise ValueError('unsupported nonzero tree/reserved root')
        j = cls(jid, hx(prev, 32), hx(merkle, 32), hx(witness, 32), int.from_bytes(hx(ver,4),'big'), int.from_bytes(hx(bits,4),'big'), int.from_bytes(hx(ntime,4),'big'))
        compact_target(j.bits)
        return j

    def node_header(self, extra1, extra2, nonce):
        if len(extra1) != 4 or len(extra2) != 4 or not 0 <= nonce <= 0xffffffff:
            raise ValueError('expected four-byte extranonces and uint32 nonce')
        return (struct.pack('<IQ', nonce, self.ntime) + self.previous + ZERO + extra1 + extra2 + bytes(16) + ZERO + self.witness + self.merkle + struct.pack('<II', self.version, self.bits) + ZERO)

    def prepared(self, extra1, extra2, nonce):
        raw = self.node_header(extra1, extra2, nonce)
        sub = raw[76:204]
        commit = b2(b2(sub) + b2(self.previous + ZERO))
        return raw[:12] + self.previous[:20] + self.previous + ZERO + commit + sub

    def submission(self, worker, extra2, nonce):
        return [worker, self.job_id, extra2.hex(), f'{self.ntime:08x}', f'{nonce:08x}']


class Session:
    def __init__(self, sock):
        self.sock = sock
        self.buffer = bytearray()
        self.revision = 0
        self.next_id = 0
        self.job = None
        self.difficulty = None
        self.extra1 = None
        self.authorized = False

    def close(self):
        # Socket ownership belongs to the caller.
        self.buffer.clear()

    def receive(self, deadline=None):
        deadline = time.monotonic() + 5 if deadline is None else deadline
        while b'\n' not in self.buffer:
            if len(self.buffer) >= MAX_LINE:
                raise ValueError('oversized message')
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError('pool message timeout')
            pending = isinstance(self.sock, ssl.SSLSocket) and self.sock.pending()
            if not pending and not select.select([self.sock], [], [], remaining)[0]:
                raise TimeoutError('pool message timeout')
            self.sock.settimeout(remaining)
            chunk = self.sock.recv(min(4096, MAX_LINE + 1 - len(self.buffer)))
            if not chunk:
                raise ValueError('pool disconnected')
            self.buffer.extend(chunk)
        pos = self.buffer.index(b'\n')
        if pos + 1 > MAX_LINE:
            raise ValueError('oversized message')
        line = bytes(self.buffer[:pos+1]); del self.buffer[:pos+1]
        msg = strict_json(line)
        if not isinstance(msg, dict):
            raise ValueError('invalid message')
        return msg

    def drain_notifications(self, deadline=None):
        # Observe already queued job/difficulty changes before hashing or submitting.
        # A remote change may still race the submission; the pool is authoritative.
        deadline = min(deadline, time.monotonic() + 5) if deadline is not None else time.monotonic() + 5
        for _ in range(128):
            pending = isinstance(self.sock, ssl.SSLSocket) and self.sock.pending()
            if not self.buffer and not pending and not select.select([self.sock], [], [], 0)[0]:
                return
            self.notification(self.receive(deadline))
        raise ValueError('too many queued notifications')

    def notification(self, msg):
        if msg.get('method') == 'mining.notify':
            job = Job.parse(msg.get('params'))
            if job != self.job:
                self.revision += 1
            self.job = job
        elif msg.get('method') == 'mining.set_difficulty':
            params = msg.get('params')
            if not isinstance(params, list) or len(params) != 1:
                raise ValueError('invalid difficulty notification')
            share_target(params[0], 1)
            if self.difficulty != params[0]:
                self.revision += 1
            self.difficulty = params[0]
        else:
            raise ValueError('unsupported notification')

    def call(self, method, params, deadline=None):
        self.next_id += 1
        ident = self.next_id
        deadline = min(deadline, time.monotonic() + 5) if deadline is not None else time.monotonic() + 5
        remaining = deadline-time.monotonic()
        if remaining <= 0: raise TimeoutError("pool request deadline reached")
        self.sock.settimeout(remaining)
        self.sock.sendall((json.dumps({'id':ident,'method':method,'params':params},separators=(',',':'))+'\n').encode())
        for _ in range(128):
            msg = self.receive(deadline)
            if msg.get('method') is not None:
                self.notification(msg)
                continue
            if type(msg.get('id')) is not int or msg['id'] != ident:
                raise ValueError('unexpected response id')
            if msg.get('error') is not None:
                raise ValueError(f'pool returned an error for {method}')
            return msg.get('result')
        raise ValueError('too many notifications')

    def subscribe(self):
        result = self.call('mining.subscribe',['PrimMiner/0.4.14-alpha'])
        if not isinstance(result,list) or len(result)!=3 or type(result[2]) is not int or result[2]!=4:
            raise ValueError('unsupported subscription result')
        self.extra1 = hx(result[1],4)

    def authorize(self, worker):
        if self.extra1 is None or self.call('mining.authorize',[worker,'']) is not True:
            raise ValueError('authorization failed')
        self.authorized = True

    def wait_job(self, deadline=None):
        deadline = min(deadline, time.monotonic() + 5) if deadline is not None else time.monotonic() + 5
        for _ in range(128):
            if self.job is not None and self.difficulty is not None:
                return
            self.notification(self.receive(deadline))
        raise ValueError('no complete job')

    def run_once(self, worker, core, multiplier=1, limit=4096):
        if not self.authorized or self.extra1 is None:
            raise ValueError('not authorized')
        self.wait_job()
        job, diff, extra2 = self.job, self.difficulty, bytes(4)
        target = share_target(diff,multiplier)
        if not 1 <= limit <= 50000:
            raise ValueError('bounded scan only')
        # C++ reference engine runs a single bounded batch; no GPU or persistent miner.
        raw = job.node_header(self.extra1, extra2, 0)
        answer = run_core([core,'scan-node',raw.hex(),target.to_bytes(32,'big').hex(),str(limit)],capture_output=True,encoding='utf-8',errors='strict',check=True,timeout=15)
        output = native_scan_json(answer.stdout)
        if output['nonce'] is None:
            return {'accepted':False,'attempted':output['attempted'],'reason':'no candidate'}
        n = output['nonce']
        digest = share_digest(job.prepared(self.extra1,extra2,n))
        if digest.hex()!=output['digest'] or int.from_bytes(digest,'big')>target:
            raise ValueError('C++/Python verification mismatch')
        # Local fixture only: production stale-job cancellation is not implemented.
        accepted = self.call('mining.submit',job.submission(worker,extra2,n)) is True
        return {'accepted':accepted,'attempted':output['attempted'],'nonce':n,'digest':digest.hex()}


    def run_bounded(self, worker, core, multiplier, limit=50000, batch=4096, extra2=bytes(4)):
        """At most one submit; never retry rejected or ambiguously acknowledged shares."""
        if not self.authorized or self.extra1 is None:
            raise ValueError('not authorized')
        if type(limit) is not int or not 1 <= limit <= 1000000 or type(batch) is not int or not 1 <= batch <= 50000 or len(extra2) != 4:
            raise ValueError('invalid bounded scan parameters')
        share_target(1, multiplier)
        started = time.monotonic()
        deadline = started + 45
        self.wait_job(deadline)
        attempted = discarded = 0
        # Remember next nonce for each job template even when difficulty changes.
        offsets = {}
        def report(reason, **more):
            elapsed = max(time.monotonic() - started, 1e-9)
            return dict(accepted=None, submitted=False, acknowledgement='not submitted',
                        automatic_retries=0, attempted=attempted,
                        discarded_batches=discarded, elapsed_seconds=round(elapsed, 3),
                        effective_hashes_per_second=round(attempted/elapsed, 1), reason=reason, **more)
        while attempted < limit and time.monotonic() < deadline:
            self.drain_notifications(deadline)
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                break
            job, diff, revision = self.job, self.difficulty, self.revision
            start = offsets.get(job, 0)
            count = min(batch, limit-attempted, (1 << 32)-start)
            if count <= 0:
                return report('nonce space exhausted')
            target = share_target(diff, multiplier)
            raw = job.node_header(self.extra1, extra2, 0)
            try:
                answer = run_core([core, 'scan-node', raw.hex(), target.to_bytes(32,'big').hex(), str(count), str(start)],
                                  capture_output=True,encoding='utf-8',errors='strict',check=True,timeout=min(15, remaining))
            except subprocess.TimeoutExpired:
                # A killed/incomplete batch contributes no verified progress.
                return report('native scan timed out; no share submitted')
            output = native_scan_json(answer.stdout)
            if 'nonce' not in output:
                raise ValueError('invalid core scan response')
            n, tried = output.get('nonce'), output.get('attempted')
            if type(tried) is not int or not 1 <= tried <= count or (n is None and tried != count) or (n is not None and (type(n) is not int or n != start+tried-1)):
                raise ValueError('invalid core scan response')
            attempted += tried; offsets[job] = start+tried
            if time.monotonic() >= deadline:
                return report('deadline reached before submission')
            self.drain_notifications(deadline)
            if self.revision != revision:
                discarded += 1
                continue
            if n is None:
                continue
            digest = share_digest(job.prepared(self.extra1, extra2, n))
            if digest.hex() != output.get('digest') or int.from_bytes(digest,'big') > target:
                raise ValueError('C++/Python verification mismatch')
            self.drain_notifications(deadline)
            if self.revision != revision:
                discarded += 1
                continue
            if time.monotonic() >= deadline:
                return report('deadline reached before submission')
            result = report('pool response', nonce=f'{n:08x}', digest=digest.hex(), job_id=job.job_id)
            result['submitted'] = True
            try:
                response = self.call('mining.submit',job.submission(worker,extra2,n),deadline=deadline)
            except (OSError, ValueError):
                # Server could have received the share before the reply was lost.
                result['acknowledgement'] = 'unknown'
                result['reason'] = 'submission not confirmed; do not retry'
                return result
            if type(response) is not bool:
                result['acknowledgement'] = 'unknown'
                result['reason'] = 'invalid acknowledgement; do not retry'
                return result
            result['accepted'] = response
            result['acknowledgement'] = 'accepted' if response else 'rejected'
            result['reason'] = 'pool accepted share' if response else 'pool rejected share'
            return result
        return report('bounded scan ended without a candidate')


def local_session(port, core, worker='local-fixture.worker', multiplier=1, limit=4096):
    # Hardcoded loopback; no user-configurable remote host or wallet.
    with socket.create_connection(('127.0.0.1',port),timeout=5) as sock:
        s = Session(sock)
        try:
            s.subscribe()
            s.authorize(worker)
            return s.run_once(worker,core,multiplier,limit)
        finally:
            s.close()
