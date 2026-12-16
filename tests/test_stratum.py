"""Real loopback TCP, synthetic pool; independent hashlib fixture validator."""
import json
import socket
import socketserver
import sys
import threading
import unittest
from pathlib import Path
from fractions import Fraction
import hashlib
import struct
import subprocess
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from stratum import Job, local_session, share_digest, compact_target, share_target, DIFF1, MAX256
CORE=sys.argv.pop(1)
FIELDS=['fixture-1', bytes(range(32)).hex(), bytes(range(32,64)).hex(), bytes(range(64,96)).hex(), '00'*32,'00'*32,'00000002','1d00ffff','6553f100']
EXTRA1='11223344'
DIFFICULTY=1e-7


def independent_hash(nonce,extra2):
    h=lambda v,n=32: hashlib.blake2b(v,digest_size=n).digest()
    prev=bytes(range(32)); merkle=bytes(range(32,64)); witness=bytes(range(64,96))
    sub=bytes.fromhex(EXTRA1+extra2)+bytes(16)+bytes(32)+witness+merkle+bytes.fromhex('02000000ffff001d')
    mask=h(prev+bytes(32)); commit=h(h(sub)+mask)
    pre=struct.pack('<IQ',nonce,1700000000)+prev[:20]+prev+bytes(32)+commit
    return h(h(pre,64)+prev+hashlib.sha3_256(pre+prev[:8]).digest())


class Pool(socketserver.StreamRequestHandler):
    def handle(self):
        def send(value):
            self.wfile.write((json.dumps(value)+'\n').encode());self.wfile.flush()
        def read(method):
            msg=json.loads(self.rfile.readline(65536)); assert msg['method']==method;return msg
        try:
            self.connection.settimeout(5)
            req=read('mining.subscribe');send({'id':req['id'],'result':[[['mining.set_difficulty','mock'],['mining.notify','mock']],EXTRA1,4],'error':None})
            send({'id':None,'method':'mining.set_difficulty','params':[DIFFICULTY]})
            send({'id':None,'method':'mining.notify','params':FIELDS})
            req=read('mining.authorize');assert req['params']==['local-fixture.worker','x'];send({'id':req['id'],'result':not self.server.reject_auth,'error':None})
            if self.server.reject_auth:return
            req=read('mining.submit');worker,jid,extra2,ntime,nonce=req['params']
            digest=independent_hash(int(nonce,16),extra2)
            target=int(DIFF1/Fraction(str(DIFFICULTY)))
            assert worker=='local-fixture.worker' and jid==FIELDS[0] and extra2=='00000000' and ntime==FIELDS[-1]
            assert len(nonce)==8 and int.from_bytes(digest,'big')<=target
            self.server.digest=digest.hex();self.server.submitted=True
            send({'id':req['id'],'result':not self.server.reject_share,'error':None})
        except Exception as exc:self.server.failure=exc


class Tests(unittest.TestCase):
    def fixture(self,reject_auth=False,reject_share=False):
        with socketserver.TCPServer(('127.0.0.1',0),Pool) as pool:
            pool.timeout=5;pool.reject_auth=reject_auth;pool.reject_share=reject_share;pool.submitted=False;pool.failure=None
            thread=threading.Thread(target=pool.handle_request,daemon=True);thread.start()
            try:
                if reject_auth:
                    with self.assertRaisesRegex(ValueError,'authorization failed'):local_session(pool.server_address[1],CORE)
                    self.assertFalse(pool.submitted)
                else:
                    result=local_session(pool.server_address[1],CORE)
                    self.assertEqual(result['accepted'],not reject_share);self.assertTrue(pool.submitted);self.assertEqual(result['digest'],pool.digest)
                    if not reject_share: print('Loopback mock share:',json.dumps(result),flush=True)
            finally:thread.join(7)
            self.assertFalse(thread.is_alive());self.assertIsNone(pool.failure)
    def test_accept(self):self.fixture()
    def test_reject_auth(self):self.fixture(reject_auth=True)
    def test_reject_share(self):self.fixture(reject_share=True)
    def test_vectors(self):
        j=Job.parse(FIELDS);x=bytes.fromhex(EXTRA1);y=bytes(4)
        for nonce in [0,1,0x12345678,0xffffffff]:
            work=j.prepared(x,y,nonce);self.assertEqual(len(work),256)
            raw=j.node_header(x,y,nonce);self.assertEqual(len(raw),236)
            expected=independent_hash(nonce,y.hex()).hex()
            self.assertEqual(share_digest(work).hex(),expected)
            self.assertEqual(subprocess.check_output([CORE,'node-share',raw.hex()],text=True).strip(),expected)
            self.assertEqual(subprocess.check_output([CORE,'prepared-share',work.hex()],text=True).strip(),expected)
    def test_targets(self):
        self.assertEqual(compact_target(0x1d00ffff),DIFF1)
        self.assertEqual(share_target(1,1),DIFF1)
        self.assertEqual(share_target(2,1),DIFF1//2)
        for bad in [0,-1,float('nan'),float('inf'),True]:
            with self.assertRaises(ValueError):share_target(bad,1)
        for bad in [0,0x1d80ffff,0x2300ffff]:
            with self.assertRaises(ValueError):compact_target(bad)
    def test_invalid_job(self):
        for index,value in [(1,'zz'*32),(3,'00'),(4,'01'*32),(5,None),(7,'00000000'),(8,'x'*8)]:
            bad=FIELDS.copy();bad[index]=value
            with self.assertRaises(ValueError):Job.parse(bad)
        with self.assertRaises(ValueError):Job.parse(FIELDS[:-1])
    def test_scan_no_candidate(self):
        j=Job.parse(FIELDS);raw=j.node_header(bytes.fromhex(EXTRA1),bytes(4),0)
        out=json.loads(subprocess.check_output([CORE,'scan-node',raw.hex(),'00'*32,'16'],text=True))
        self.assertEqual(out,{'nonce':None,'attempted':16})
        for limit in ['0','50001','1x']:
            self.assertNotEqual(subprocess.run([CORE,'scan-node',raw.hex(),'ff'*32,limit],capture_output=True).returncode,0)

if __name__=='__main__':unittest.main(verbosity=2)
