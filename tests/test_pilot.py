"""0.3 readiness tests. All sockets are local; no live shares or addresses."""
import hashlib
import os
import json
import socket
import subprocess
import sys
import threading
import unittest
from pathlib import Path
from unittest.mock import patch
from types import SimpleNamespace
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from stratum import Session, Job, DIFF1, share_digest
from testnet_pilot import config, valid_worker
CORE=sys.argv.pop(1)
PILOT_PREFIX=[os.environ['PRIMMINER_PILOT_EXE']] if os.environ.get('PRIMMINER_PILOT_EXE') else [sys.executable,str(Path(__file__).resolve().parents[1]/'tools/testnet_pilot.py')]
FIELDS=['pilot-a',bytes(range(32)).hex(),bytes(range(32,64)).hex(),bytes(range(64,96)).hex(),'00'*32,'00'*32,'00000002','1d00ffff','6553f100']
EXTRA=bytes.fromhex('11223344')


def wire(sock, msg):
    sock.sendall((json.dumps(msg)+'\n').encode())


def address_fixture():
    # Construct synthetic v0 witness-program address; not a wallet or payment destination.
    alphabet='qpzry9x8gf2tvdw0s3jn54khce6mua7l'
    data=[0]+[0]*32
    chk=1
    for v in [3,3,0,26,22]+data+[0]*6:
        top=chk>>25;chk=((chk&0x1ffffff)<<5)^v
        for i,g in enumerate([0x3b6a57b2,0x26508e6d,0x1ea119fa,0x3d4233dd,0x2a1462b3]):
            if (top>>i)&1:chk^=g
    chk^=1
    return 'zv1'+''.join(alphabet[x] for x in data+[(chk>>(5*(5-i)))&31 for i in range(6)])


class Tests(unittest.TestCase):
    def test_explicit_nonzero_range(self):
        job=Job.parse(FIELDS);raw=job.node_header(EXTRA,bytes(4),0)
        out=json.loads(subprocess.check_output([CORE,'scan-node',raw.hex(),'ff'*32,'1','12345'],text=True))
        self.assertEqual(out['nonce'],12345);self.assertEqual(out['attempted'],1)
        self.assertEqual(out['digest'],share_digest(job.prepared(EXTRA,bytes(4),12345)).hex())
        for start,limit in [('4294967295','2'),('-1','1'),('4294967296','1'),('1x','1')]:
            self.assertNotEqual(subprocess.run([CORE,'scan-node',raw.hex(),'ff'*32,limit,start],capture_output=True).returncode,0)
        out=json.loads(subprocess.check_output([CORE,'scan-node',raw.hex(),'ff'*32,'1','4294967295'],text=True))
        self.assertEqual(out['nonce'],4294967295)
    def test_bech32_and_confirmation(self):
        addr=address_fixture();self.assertTrue(valid_worker(addr));self.assertTrue(valid_worker(addr+'.test'))
        for bad in ['bad','zv1invalid',addr[:-1]+('q' if addr[-1]!='q' else 'p'),addr+'.a.b',addr.upper()]:self.assertFalse(valid_worker(bad))
        args=SimpleNamespace(confirm_testnet=False,host='127.0.0.1',port=1,mode='probe')
        with self.assertRaisesRegex(ValueError,'confirm-testnet'):config(args)
        args.confirm_testnet=True;config(args)
        args.host='https://example.com'
        with self.assertRaises(ValueError):config(args)
    def session(self,a):
        s=Session(a);s.extra1=EXTRA;s.authorized=True;s.job=Job.parse(FIELDS);s.difficulty=1e-14
        return s
    def test_no_candidate_nonoverlap(self):
        a,b=socket.socketpair()
        with a,b:
            s=self.session(a);s.difficulty=1e100
            calls=[];real=subprocess.run
            def spy(args,**kw):calls.append((int(args[-1]),int(args[-2])));return real(args,**kw)
            with patch('stratum.subprocess.run',side_effect=spy):res=s.run_bounded('fixture',CORE,1,limit=13,batch=5)
            self.assertEqual(calls,[(0,5),(5,5),(10,3)]);self.assertEqual(res['attempted'],13);self.assertFalse(res['submitted'])
    def test_stale_candidate_and_accept(self):
        a,b=socket.socketpair()
        with a,b:
            s=self.session(a);new=FIELDS.copy();new[0]='pilot-b';new[-1]='6553f101'
            real=subprocess.run;sent=[];errors=[];calls=[]
            def spy(args,**kw):
                out=real(args,**kw);calls.append(args[-1])
                if len(calls)==1:wire(b,{'method':'mining.notify','params':new,'id':None})
                return out
            def server():
                try:
                    b.settimeout(5);raw=b''
                    while b'\n' not in raw:raw+=b.recv(4096)
                    m=json.loads(raw);sent.append(m)
                    self.assertEqual(m['params'][1],'pilot-b');self.assertEqual(m['params'][3],new[-1]);self.assertEqual(m['params'][4],'00000000')
                    j=Job.parse(new);self.assertLessEqual(int.from_bytes(share_digest(j.prepared(EXTRA,bytes(4),0)),'big'),(1<<256)-1)
                    wire(b,{'id':m['id'],'result':True,'error':None})
                except Exception as e:errors.append(e)
            t=threading.Thread(target=server,daemon=True);t.start()
            with patch('stratum.subprocess.run',side_effect=spy):res=s.run_bounded('fixture',CORE,1,limit=10,batch=2)
            t.join(6);self.assertFalse(t.is_alive());self.assertEqual(errors,[]);self.assertEqual(len(sent),1)
            self.assertTrue(res['accepted']);self.assertEqual(res['discarded_batches'],1);self.assertEqual(res['attempted'],2)
            print('Stale-job test:',json.dumps(res),flush=True)
    def test_difficulty_change_discards_candidate(self):
        a,b=socket.socketpair()
        with a,b:
            s=self.session(a);real=subprocess.run;starts=[]
            def spy(args,**kw):
                result=real(args,**kw);starts.append(int(args[-1]))
                if len(starts)==1:wire(b,{'method':'mining.set_difficulty','params':[1e100],'id':None})
                return result
            with patch('stratum.subprocess.run',side_effect=spy):res=s.run_bounded('fixture',CORE,1,limit=5,batch=2)
            self.assertFalse(res['submitted']);self.assertEqual(res['discarded_batches'],1);self.assertEqual(starts,[0,1,3]);self.assertEqual(res['attempted'],5)
    def test_probe_protocol(self):
        # Invoke the same Session path as the CLI's subscribe-only probe.
        a,b=socket.socketpair()
        with a,b:
            received=[]
            def server():
                b.settimeout(5);raw=b''
                while b'\n' not in raw:raw+=b.recv(4096)
                req=json.loads(raw);received.append(req['method']);wire(b,{'id':req['id'],'result':[[],EXTRA.hex(),4],'error':None})
                wire(b,{'method':'mining.set_difficulty','params':[1.0],'id':None});wire(b,{'method':'mining.notify','params':FIELDS,'id':None})
            t=threading.Thread(target=server);t.start();s=Session(a);s.subscribe();s.wait_job();s.drain_notifications();t.join(5)
            self.assertEqual(received,['mining.subscribe']);self.assertFalse(s.authorized);self.assertEqual(s.job.job_id,FIELDS[0])
    def test_cli_tcp_probe_and_pilot(self):
        import socketserver
        for mode in ('probe','pilot'):
            messages=[];errors=[];address=address_fixture()+'.fixture'
            class Handler(socketserver.StreamRequestHandler):
                def handle(self):
                    self.connection.settimeout(5)
                    try:
                        def recv(method):
                            m=json.loads(self.rfile.readline(65536));messages.append(m['method']);assert m['method']==method;return m
                        def send(m):
                            self.wfile.write((json.dumps(m)+'\n').encode());self.wfile.flush()
                        q=recv('mining.subscribe');send({'id':q['id'],'result':[[],EXTRA.hex(),4],'error':None})
                        send({'method':'mining.set_difficulty','params':[1e-14],'id':None});send({'method':'mining.notify','params':FIELDS,'id':None})
                        if mode=='probe':
                            assert self.rfile.read(1)==b'';return
                        q=recv('mining.authorize');assert q['params']==[address,'x'];send({'id':q['id'],'result':True,'error':None})
                        q=recv('mining.submit');worker,jid,extra2,ntime,nonce=q['params'];assert worker==address and jid==FIELDS[0] and ntime==FIELDS[-1]
                        assert len(bytes.fromhex(extra2))==4 and len(nonce)==8
                        # Independent fixture digest, not the client Job implementation.
                        h=lambda data,n=32: hashlib.blake2b(data,digest_size=n).digest()
                        import struct
                        prev=bytes(range(32));sub=EXTRA+bytes.fromhex(extra2)+bytes(16)+bytes(32)+bytes(range(64,96))+bytes(range(32,64))+bytes.fromhex('02000000ffff001d')
                        pre=struct.pack('<IQ',int(nonce,16),int(ntime,16))+prev[:20]+prev+bytes(32)+h(h(sub)+h(prev+bytes(32)))
                        digest=h(h(pre,64)+prev+hashlib.sha3_256(pre+prev[:8]).digest())
                        self.server.digest=digest.hex();send({'id':q['id'],'result':True,'error':None})
                        assert self.rfile.read(1)==b''
                    except Exception as e:errors.append(e)
            with socketserver.TCPServer(('127.0.0.1',0),Handler) as pool:
                pool.timeout=20;thread=threading.Thread(target=pool.handle_request,daemon=True);thread.start()
                cmd=PILOT_PREFIX+[mode,'--host','127.0.0.1','--port',str(pool.server_address[1]),'--transport','tcp','--confirm-testnet']
                if mode=='pilot':cmd+=['--worker',address,'--core',CORE,'--hash-limit','10']
                r=subprocess.run(cmd,capture_output=True,text=True,timeout=25);thread.join(6)
                self.assertFalse(thread.is_alive());self.assertEqual(errors,[]);self.assertEqual(r.returncode,0,r.stderr)
                result=json.loads(r.stdout)
                if mode=='probe':self.assertFalse(result['submitted']);self.assertEqual(messages,['mining.subscribe'])
                else:
                    self.assertTrue(result['accepted']);self.assertEqual(result['digest'],pool.digest);self.assertEqual(messages,['mining.subscribe','mining.authorize','mining.submit'])
                    print('CLI pilot fixture:',json.dumps(result),flush=True)

    def test_partial_and_oversize(self):
        a,b=socket.socketpair()
        with a,b:
            s=Session(a);b.sendall(b'{"id":1');b.close()
            with self.assertRaisesRegex(ValueError,'disconnected'):s.receive()
        a,b=socket.socketpair()
        with a,b:
            s=Session(a);b.sendall(b'x'*65536)
            with self.assertRaisesRegex(ValueError,'oversized'):s.receive()

if __name__=='__main__':unittest.main(verbosity=2)
