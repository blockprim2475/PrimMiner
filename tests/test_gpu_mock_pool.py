"""Local transport/state tests. CPU-surrogate scanner is not GPU evidence."""
import json
import os
import subprocess
import sys
import unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from gpu_mock_pool import (COUNT, DIFFICULTY, EXTRA1, EXTRA2, fields,
                           expected_candidates, run_suite, verify_scan)
from stratum import Job, share_target
CORE=str(Path(sys.argv.pop(1)).resolve())
BACKEND="CPU reference surrogate (CI only)"


def surrogate(job):
    # Exercise C++ node preparation/nonce scanning via real CLI, independently
    # check all hits in the Python mock harness. The header/count preflight
    # metadata here is deliberately synthetic; real OpenCL fixtures separately
    # exercise the target kernel and preflight in CPU runtime CI.
    raw=Job.parse(fields(job)).node_header(EXTRA1,EXTRA2,0).hex()
    target=share_target(DIFFICULTY,1).to_bytes(32,"big").hex()
    start=0;candidates=[]
    while start<COUNT:
        r=json.loads(subprocess.check_output([CORE,"scan-node",raw,target,str(COUNT-start),str(start)],text=True,timeout=5))
        tried=r["attempted"]
        if not 1<=tried<=COUNT-start:raise AssertionError("CPU scan accounting")
        if r["nonce"] is not None:candidates.append({"nonce":r["nonce"],"digest":r["digest"]})
        start+=tried
    return {"backend":BACKEND,"job":job,"attempted":COUNT,"verified_digests":68,
            "preflight_flags":51,"candidates":candidates}


class Tests(unittest.TestCase):
    def test_mock_scenarios(self):
        calls=[]
        def scan(job):
            calls.append(job);return surrogate(job)
        result=run_suite(scan,BACKEND)
        self.assertEqual(calls,[1,2,2,2])
        self.assertEqual(result["completed_target_nonces"],1024)
        self.assertEqual(result["stale_batches_discarded"],1)
        self.assertEqual(result["mock_shares_submitted"],3)
        self.assertEqual(result["mock_accepted"],1)
        self.assertEqual(result["mock_rejected"],1)
        self.assertEqual(result["mock_acknowledgement_unknown"],1)
        self.assertEqual(result["automatic_retries"],0)
        self.assertTrue(all(x["submitted_nonce"]==39 for x in result["scenarios"]))
        print("Local mock pool fixture:",json.dumps(result),flush=True)
    def test_corrupt_candidates(self):
        r=surrogate(1)
        self.assertEqual(r["candidates"],expected_candidates(1))
        for bad in [r["candidates"][:-1],r["candidates"]+[{"nonce":255,"digest":"0"*64}],
                    [dict(r["candidates"][0],digest="0"*64)]+r["candidates"][1:]]:
            with self.assertRaises(ValueError):
                verify_scan(dict(r,candidates=bad),1,BACKEND)
        with self.assertRaises(ValueError):verify_scan(dict(r,attempted=0),1,BACKEND)
        with self.assertRaises(ValueError):verify_scan(r,1,"OpenCL GPU")
    def test_reject_public_options_and_invalid_index(self):
        script=[os.environ["PRIMMINER_PILOT_EXE"]] if os.getenv("PRIMMINER_PILOT_EXE") else [sys.executable,str(Path(__file__).resolve().parents[1]/"tools"/"testnet_pilot.py")]
        for args in [["--gpu-index","0"],["--gpu-index","1","--host","127.0.0.1"],
                     ["--gpu-index","1","--worker","local-fixture.worker"]]:
            p=subprocess.run(script+["gpu-mock-pool","--core",CORE]+args,capture_output=True,text=True,timeout=10)
            self.assertNotEqual(p.returncode,0)
            self.assertNotIn('"mock_shares_submitted"',p.stdout)
    def test_mock_cli_bounds(self):
        for a in [["0","1"],["1","0"],["1","3"],["65","2"],["1","-1"],["1","2x"]]:
            p=subprocess.run([CORE,"gpu-mock-scan"]+a,capture_output=True,text=True,timeout=5)
            self.assertEqual(p.returncode,1)
            self.assertIn("mock",p.stderr.lower())
            self.assertNotIn('"candidates"',p.stdout)


if __name__=="__main__":unittest.main(verbosity=2)
