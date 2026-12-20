"""Variable-work GPU pilot protocol and fail-closed gates, offline only."""
import hashlib
import json
import os
import socket
import subprocess
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from gpu_pilot import run_private_suite,run_bounded,verify_scan
from gpu_mock_pool import EXTRA1,EXTRA2,WORKER,DIFFICULTY,fields
from stratum import Job,Session,share_target
from testnet_pilot import config
CORE=str(Path(sys.argv.pop(1)).resolve())
BACKEND="CPU reference surrogate (CI only)"
PILOT=[os.environ["PRIMMINER_PILOT_EXE"]] if os.getenv("PRIMMINER_PILOT_EXE") else [sys.executable,str(Path(__file__).resolve().parents[1]/"tools/testnet_pilot.py")]


def surrogate(raw,target,start,count,timeout):
    # C++ CPU reference path; preflight metadata is synthetic, not physical GPU evidence.
    cursor=start;hits=[]
    while cursor<start+count:
        r=json.loads(subprocess.check_output([CORE,"scan-node",raw.hex(),
                     target.to_bytes(32,"big").hex(),str(start+count-cursor),str(cursor)],text=True,timeout=timeout))
        if not 1<=r["attempted"]<=start+count-cursor:raise AssertionError("invalid reference accounting")
        if r["nonce"] is not None:hits.append(r)
        cursor+=r["attempted"]
    reply=dict(backend=BACKEND,start=start,attempted=count,verified_digests=68,
               preflight_flags=51,verified_flags=count,candidate_count=len(hits),nonce=None)
    if hits:reply.update(nonce=hits[0]["nonce"],digest=hits[0]["digest"])
    return reply


def address():
    raw=bytes([66])+bytes(range(20))
    raw+=hashlib.sha3_256(hashlib.sha3_256(raw).digest()).digest()[:4]
    n=int.from_bytes(raw,"big");out=""
    while n:
        n,rem=divmod(n,58);out="123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz"[rem]+out
    return out


class Tests(unittest.TestCase):
    def test_private_suite(self):
        r=run_private_suite(surrogate,BACKEND)
        self.assertFalse(r["public_network"])
        self.assertEqual([r[k] for k in ("completed_target_nonces","stale_batches_discarded","mock_shares_submitted",
            "mock_accepted","mock_rejected","mock_acknowledgement_unknown","automatic_retries")],[1024,1,3,1,1,1,0])
        print(json.dumps(r),flush=True)

    def test_invalid_scan(self):
        job=Job.parse(fields(2));target=share_target(DIFFICULTY,1)
        raw=job.node_header(EXTRA1,EXTRA2,0)
        r=surrogate(raw,target,32,128,5)
        self.assertEqual(r["candidate_count"],2)
        self.assertEqual(verify_scan(r,BACKEND,job,EXTRA1,EXTRA2,target,32,128)[0],39)
        for change in [dict(backend="other"),dict(start=0),dict(attempted=127),dict(verified_flags=127),
                       dict(preflight_flags=50),dict(candidate_count=129),dict(digest="00"*32),dict(nonce=31)]:
            with self.assertRaises(ValueError):verify_scan(dict(r,**change),BACKEND,job,EXTRA1,EXTRA2,target,32,128)
        empty=surrogate(raw,0,0,32,5);self.assertIsNone(verify_scan(empty,BACKEND,job,EXTRA1,EXTRA2,0,0,32))
        del empty["nonce"]
        with self.assertRaises(ValueError):verify_scan(empty,BACKEND,job,EXTRA1,EXTRA2,0,0,32)

    def test_nonoverlap_budget_and_difficulty_change(self):
        a,b=socket.socketpair()
        with a,b:
            s=Session(a);s.authorized=True;s.extra1=EXTRA1;s.job=Job.parse(fields(2));s.difficulty=DIFFICULTY
            calls=[]
            def scan(raw,target,start,count,timeout):
                calls.append((start,count))
                r=surrogate(raw,target,start,count,timeout)
                if len(calls)==1:b.sendall(b'{"id":null,"method":"mining.set_difficulty","params":[1e100]}\n')
                return r
            r=run_bounded(s,WORKER,scan,limit=150,batch=50,backend=BACKEND)
            self.assertEqual(calls,[(0,50),(50,50),(100,50)])
            self.assertEqual(r["discarded_batches"],1)
            self.assertEqual(r["attempted"],150);self.assertFalse(r["submitted"])
            r=run_bounded(s,WORKER,surrogate,limit=20,batch=1,backend=BACKEND)
            self.assertEqual(r["attempted"],8);self.assertEqual(r["batches"],8);self.assertFalse(r["submitted"])

    def test_config(self):
        args=SimpleNamespace(mode="gpu-pilot",host="testpool.zeevcoin.com",port=13038,worker=address(),core=CORE,
            hash_limit=8192,batch=2048,multiplier=1,confirm_testnet=True,confirm_payout=True,confirm_gpu=True,
            confirm_submit=True,confirm_local_fixture=True,gpu_index=1)
        config(args)
        for name,value in [("host","127.0.0.1"),("port",13037),("confirm_testnet",False),("confirm_payout",False),
                           ("confirm_gpu",False),("confirm_submit",False),("confirm_local_fixture",False),
                           ("gpu_index",0),("gpu_index",65),("multiplier",None),("multiplier",0),("hash_limit",8193),("batch",2049)]:
            with self.subTest(name=name,value=value),self.assertRaises(ValueError):
                config(SimpleNamespace(**(vars(args)|{name:value})))

    def test_packaged_bounds(self):
        for args in [
            ["gpu-pilot-fixture","--core",CORE,"--gpu-index","0","--confirm-gpu"],
            ["gpu-pilot-fixture","--core",CORE,"--gpu-index","1"],
            ["gpu-pilot-fixture","--core",CORE,"--gpu-index","1","--confirm-gpu","--host","127.0.0.1"],
            ["gpu-pilot","--host","127.0.0.1","--port","1"],
        ]:
            r=subprocess.run(PILOT+args,text=True,capture_output=True,timeout=10)
            self.assertNotEqual(r.returncode,0);self.assertNotIn('"mock_shares_submitted"',r.stdout)

    def test_native_bounds(self):
        raw=Job.parse(fields(2)).node_header(EXTRA1,EXTRA2,0).hex()
        for args in [
            ["0",raw,"ff"*32,"1","0","--confirm-local-gpu"],
            ["1",raw,"ff"*32,"2049","0","--confirm-local-gpu"],
            ["1",raw,"ff"*32,"2","4294967295","--confirm-local-gpu"],
            ["1","ff"+raw[2:],"ff"*32,"1","0","--confirm-local-gpu"],
            ["1",raw,"ff"*32,"1","0","--no"],
        ]:
            r=subprocess.run([CORE,"gpu-pilot-scan"]+args,text=True,capture_output=True,timeout=5)
            self.assertEqual(r.returncode,1);self.assertNotIn('"verified_flags"',r.stdout)


if __name__=="__main__":unittest.main(verbosity=2)
