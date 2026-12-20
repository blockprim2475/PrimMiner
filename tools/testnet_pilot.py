#!/usr/bin/env python3
"""Developer-only testnet probe and one-share CPU/GPU pilot, explicitly invoked.
No mainnet mode, default endpoint, private keys, background mining, or retries.
"""
import argparse
import hashlib
import json
import re
import secrets
import socket
import ssl
import sys
from pathlib import Path
from stratum import Session, share_target


def valid_worker(value):
    """Checksum/format validation only. Ownership is checked outside this app."""
    if not isinstance(value,str):
        return False
    address, dot, worker = value.partition('.')
    if dot and not re.fullmatch(r'[A-Za-z0-9_-]{1,32}', worker):
        return False
    if address.startswith('zv1'):
        # Node uses the same HRP on mainnet and testnet; v0 only is supported
        # here. Never classify the network solely by this string.
        if not re.fullmatch(r'[a-z0-9]{8,90}',address):
            return False
        alphabet='qpzry9x8gf2tvdw0s3jn54khce6mua7l'
        try:
            values=[alphabet.index(c) for c in address[3:]]
        except ValueError:
            return False
        if len(values)<8 or values[0]!=0:
            return False
        chk=1
        for v in [ord(c)>>5 for c in 'zv']+[0]+[ord(c)&31 for c in 'zv']+values:
            top=chk>>25; chk=((chk&0x1ffffff)<<5)^v
            for i,g in enumerate([0x3b6a57b2,0x26508e6d,0x1ea119fa,0x3d4233dd,0x2a1462b3]):
                if (top>>i)&1: chk ^= g
        if chk!=1:
            return False
        acc=bits=0; program=[]
        for v in values[1:-6]:
            acc=(acc<<5)|v; bits+=5
            while bits>=8:
                bits-=8; program.append((acc>>bits)&255)
            acc &= (1<<bits)-1
        return bits<5 and acc==0 and len(program) in (20,32)

    # ZEEVTest.cs: PUBKEY_ADDRESS=66, SCRIPT_ADDRESS=127; both use a
    # 20-byte hash and Base58Check checksum. Hashes.Hash256 in this chain
    # is *double SHA3-256*, not Bitcoin double SHA256.
    alphabet='123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz'
    if not 26<=len(address)<=35 or any(c not in alphabet for c in address):
        return False
    n=0
    for c in address:
        n=n*58+alphabet.index(c)
    prefix_zeros=len(address)-len(address.lstrip('1'))
    decoded=bytes(prefix_zeros)+n.to_bytes((n.bit_length()+7)//8,'big')
    if len(decoded)!=25 or decoded[0] not in (66,127):
        return False
    payload,checksum=decoded[:-4],decoded[-4:]
    return hashlib.sha3_256(hashlib.sha3_256(payload).digest()).digest()[:4]==checksum


def config(args):
    if not args.confirm_testnet:
        raise ValueError('explicit --confirm-testnet is required; verify network identity with pool operator')
    if not re.fullmatch(r'[A-Za-z0-9.-]{1,253}',args.host) or args.host.startswith('.') or not 1<=args.port<=65535:
        raise ValueError('specify a hostname or IPv4 address and valid port, not a URL')
    if args.mode in ('pilot','gpu-pilot'):
        if not getattr(args,'confirm_payout',False):
            raise ValueError('explicit --confirm-payout is required: independently verify testnet wallet ownership and pool multiplier')
        if args.mode=='pilot' and args.host.lower().rstrip('.')=='testpool.zeevcoin.com' and args.port!=13037:
            raise ValueError('this bounded CPU pilot only uses the published CPU listener (13037); other published profiles are probe-only')
        if not args.worker or not valid_worker(args.worker):
            raise ValueError('pilot requires a checksummed ZEEV testnet Base58 or zv1 witness v0 payout address, optionally .worker')
        if not args.core or not Path(args.core).is_file():
            raise ValueError('pilot requires the built primminer-cli executable path')
        if not 1<=args.hash_limit<=1000000 or not 1<=args.batch<=50000:
            raise ValueError('hash limit 1..1000000; batch 1..50000')
        if args.mode=='gpu-pilot' and args.multiplier is None:
            raise ValueError('GPU pilot requires explicit operator-confirmed --multiplier')
        share_target(1,args.multiplier)
        if args.mode=='gpu-pilot':
            from gpu_pilot import HASH_CAP,BATCH_MAX
            if args.host.lower()!='testpool.zeevcoin.com' or args.port!=13038:
                raise ValueError('GPU pilot restricted to previously published testnet GPU profile; reconfirm with operator')
            if not getattr(args,'confirm_gpu',False) or not 1<=getattr(args,'gpu_index',0)<=64:
                raise ValueError('explicit --confirm-gpu and local GPU index 1..64 required')
            if not getattr(args,'confirm_local_fixture',False):
                raise ValueError('explicit --confirm-local-fixture required after successful physical variable-job fixture')
            if not getattr(args,'confirm_submit',False):
                raise ValueError('explicit --confirm-submit required for at most one testnet share')
            if args.worker.startswith('zv1'):
                raise ValueError('GPU pilot requires testnet Base58 address (witness prefix is shared with mainnet)')
            if not 1<=args.hash_limit<=HASH_CAP or not 1<=args.batch<=BATCH_MAX:
                raise ValueError('GPU pilot limit 1..8192 and batch 1..2048')


def connect(args):
    raw=socket.create_connection((args.host,args.port),timeout=5)
    if args.transport=='tcp':
        return raw
    try:
        return ssl.create_default_context().wrap_socket(raw,server_hostname=args.host)
    except BaseException:
        raw.close();raise


def main():
    if len(sys.argv)>1 and sys.argv[1]=="gpu-pilot-fixture":
        from gpu_pilot import gpu_scanner,run_private_suite
        fixture=argparse.ArgumentParser(description="Private variable-job GPU pilot fixture")
        fixture.add_argument("--core",required=True)
        fixture.add_argument("--gpu-index",required=True,type=int)
        fixture.add_argument("--confirm-gpu",required=True,action="store_true")
        opts=fixture.parse_args(sys.argv[2:])
        try:
            print(json.dumps(run_private_suite(gpu_scanner(opts.core,opts.gpu_index)),indent=2))
            return 0
        except Exception as exc:
            print(f"GPU variable-job pilot fixture failed: {exc}",file=sys.stderr)
            return 1
    if len(sys.argv)>1 and sys.argv[1]=="gpu-mock-pool":
        from gpu_mock_pool import gpu_scanner,run_suite
        mock=argparse.ArgumentParser(description="Fixed local GPU mock-pool fixture")
        mock.add_argument("--core",required=True)
        mock.add_argument("--gpu-index",required=True,type=int)
        opts=mock.parse_args(sys.argv[2:])
        try:
            report=run_suite(gpu_scanner(opts.core,opts.gpu_index),"OpenCL GPU")
            print(json.dumps(report,indent=2))
            return 0
        except Exception as exc:
            print(f"GPU mock-pool diagnostic failed: {exc}",file=sys.stderr)
            return 1
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('mode',choices=['probe','pilot','gpu-pilot'])
    p.add_argument('--host',required=True);p.add_argument('--port',required=True,type=int)
    p.add_argument('--transport',choices=['tls','tcp'],default='tls')
    p.add_argument('--confirm-testnet',action='store_true',help='operator confirmed this is a testnet listener')
    p.add_argument('--confirm-payout',action='store_true',help='independently verified payout address in your own testnet wallet and pool multiplier')
    p.add_argument('--worker',help='testnet payout address, optionally .worker; not a private key')
    p.add_argument('--core',help='path to built primminer-cli executable')
    p.add_argument('--multiplier',type=float,help='operator-confirmed deployed multiplier; required for GPU pilot')
    p.add_argument('--hash-limit',type=int);p.add_argument('--batch',type=int)
    p.add_argument('--gpu-index',type=int,default=0)
    p.add_argument('--confirm-gpu',action='store_true',help='explicitly authorize bounded local GPU work')
    p.add_argument('--confirm-local-fixture',action='store_true',help='attest this GPU passed the local variable-job fixture in this build')
    p.add_argument('--confirm-submit',action='store_true',help='authorize at most one testnet share attempt')
    args=p.parse_args()
    if args.multiplier is None and args.mode!='gpu-pilot':args.multiplier=1.0
    if args.hash_limit is None:args.hash_limit=8192 if args.mode=='gpu-pilot' else 50000
    if args.batch is None:args.batch=2048 if args.mode=='gpu-pilot' else 4096
    try:
        config(args)
        with connect(args) as sock:
            session=Session(sock)
            try:
                session.subscribe()
                if args.mode=='probe':
                    session.wait_job();session.drain_notifications()
                    result={'mode':'probe','subscribed':True,'authorized':False,'submitted':False,
                            'difficulty':session.difficulty,'job_id':session.job.job_id,
                            'bits':f'{session.job.bits:08x}','ntime':f'{session.job.ntime:08x}',
                            'extranonce2_bytes':4,'network':'operator-declared testnet; not independently authenticated'}
                else:
                    session.authorize(args.worker)
                    if args.mode=='gpu-pilot':
                        from gpu_pilot import gpu_scanner,run_bounded
                        result=run_bounded(session,args.worker,gpu_scanner(args.core,args.gpu_index),
                                           args.multiplier,args.hash_limit,args.batch,secrets.token_bytes(4))
                    else:
                        result=session.run_bounded(args.worker,str(Path(args.core).resolve()),args.multiplier,args.hash_limit,args.batch,secrets.token_bytes(4))
                    result['mode']=args.mode;result['network']='operator-declared testnet; not independently authenticated'
                print(json.dumps(result,indent=2))
                return 0 if args.mode=='probe' or result.get('accepted') is True else 3
            finally:session.close()
    except Exception as exc:
        print(f'Testnet diagnostic failed: {exc}',file=sys.stderr);return 1

if __name__=='__main__':sys.exit(main())
