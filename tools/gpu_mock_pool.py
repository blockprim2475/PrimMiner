"""Fixed, opt-in local GPU protocol diagnostic. No configurable host or wallet."""
import json
import socket
import sys
import threading
from pathlib import Path
from stratum import Job, Session, share_digest, share_target, run_core

EXTRA1=bytes.fromhex("11223344")
EXTRA2=bytes(4)
WORKER="local-fixture.worker"
DIFFICULTY=1e-8
COUNT=256
EXPECTED={1:[12,110,123,132],2:[39,143,186]}


def fields(job):
    if job not in (1,2):
        raise ValueError("unknown fixture job")
    return ["mock-a" if job==1 else "mock-b",bytes(range(32)).hex(),
            bytes(range(32,64)).hex(),bytes(range(64,96)).hex(),"00"*32,"00"*32,
            "00000002","1d00ffff",f"{0x6553f100+job-1:08x}"]


def expected_candidates(job):
    work=Job.parse(fields(job))
    target=share_target(DIFFICULTY,1)
    candidates=[]
    for n in range(COUNT):
        digest=share_digest(work.prepared(EXTRA1,EXTRA2,n))
        if int.from_bytes(digest,"big")<=target:
            candidates.append({"nonce":n,"digest":digest.hex()})
    if [c["nonce"] for c in candidates]!=EXPECTED[job]:
        raise RuntimeError("independent mock fixture candidate list changed")
    return candidates


def verify_scan(result,job,backend):
    if (not isinstance(result,dict) or result.get("backend")!=backend or
        type(result.get("job")) is not int or result["job"]!=job or
        type(result.get("attempted")) is not int or result["attempted"]!=COUNT or
        result.get("verified_digests")!=68 or result.get("preflight_flags")!=51):
        raise ValueError("invalid or incomplete mock scan response")
    candidates=result.get("candidates")
    if (not isinstance(candidates,list) or
        any(not isinstance(c,dict) or type(c.get("nonce")) is not int for c in candidates) or
        candidates!=expected_candidates(job)):
        raise ValueError("GPU/mock candidate mismatch against independent Python reference")
    return candidates[0]


def gpu_scanner(core,index):
    core=Path(core).resolve()
    if not core.is_file() or not 1<=index<=64:
        raise ValueError("valid local primminer-cli and GPU entry 1..64 required")
    def scan(job):
        print(f"Running bounded GPU mock job {job}...",file=sys.stderr,flush=True)
        r=run_core([str(core),"gpu-mock-scan",str(index),str(job)],
                   capture_output=True,text=True,timeout=20)
        if r.returncode:
            raise RuntimeError("GPU mock scan blocked or failed: "+r.stderr.strip()[:512])
        if len(r.stdout)>32768:
            raise ValueError("oversized scan response")
        return json.loads(r.stdout)
    return scan


def exchange(scanner,backend,replace,reply):
    """One private socketpair session, one submission maximum, no retries.

    The server thread sends fixed jobs only over its own connected socketpair
    endpoint. Windows implements socketpair with private loopback sockets.
    No public listener, DNS, host string or external network connection.
    """
    ready=threading.Event()
    update_sent=threading.Event()
    errors=[]
    submitted=[]
    result=None
    scans=stale=0
    client,server=socket.socketpair()
    with client,server:
        def mock_server():
            try:
                server.settimeout(25)
                with server.makefile("rwb") as wire:
                    def recv(method):
                        raw=wire.readline(65537)
                        if not raw or len(raw)>65536:
                            raise ValueError("missing or oversized request")
                        msg=json.loads(raw)
                        if msg.get("method")!=method or type(msg.get("id")) is not int:
                            raise ValueError("unexpected mock request")
                        return msg
                    def send(msg):
                        wire.write((json.dumps(msg)+"\n").encode());wire.flush()
                    def answer(req,value):
                        send({"id":req["id"],"result":value,"error":None})
                    req=recv("mining.subscribe");answer(req,[[],EXTRA1.hex(),4])
                    send({"id":None,"method":"mining.set_difficulty","params":[DIFFICULTY]})
                    send({"id":None,"method":"mining.notify","params":fields(1 if replace else 2)})
                    req=recv("mining.authorize")
                    if req.get("params")!=[WORKER,""]:raise ValueError("unexpected synthetic worker")
                    answer(req,True)
                    if replace:
                        if not ready.wait(25):raise TimeoutError("mock scan never started")
                        send({"id":None,"method":"mining.notify","params":fields(2)})
                        update_sent.set()
                    req=recv("mining.submit")
                    candidate=expected_candidates(2)[0]
                    # Server verifies the exact current job, nonce and synthetic worker.
                    if req.get("params")!=Job.parse(fields(2)).submission(WORKER,EXTRA2,candidate["nonce"]):
                        raise ValueError("stale or unexpected mock submission")
                    submitted.append(req["params"])
                    if reply is None:
                        server.shutdown(socket.SHUT_RDWR)
                    else:
                        answer(req,reply)
                        if wire.read(1)!=b"":raise ValueError("unexpected second submission")
            except (OSError,ValueError,RuntimeError,TimeoutError) as exc:
                errors.append(str(exc))
                update_sent.set()
        t=threading.Thread(target=mock_server,daemon=True)
        t.start()
        s=Session(client)
        try:
            s.subscribe();s.authorize(WORKER);s.wait_job()
            expected_job=1 if replace else 2
            if s.extra1!=EXTRA1 or s.job!=Job.parse(fields(expected_job)) or s.difficulty!=DIFFICULTY:
                raise ValueError("unexpected mock job parameters")
            revision=s.revision
            ready.set()
            first=verify_scan(scanner(expected_job),expected_job,backend);scans+=1
            if replace:
                if not update_sent.wait(5):raise TimeoutError("mock replacement not delivered")
                s.drain_notifications()
                if s.revision==revision or s.job!=Job.parse(fields(2)) or s.difficulty!=DIFFICULTY:
                    raise ValueError("replacement not observed")
                stale+=1
                revision=s.revision
                first=verify_scan(scanner(2),2,backend);scans+=1
            s.drain_notifications()
            if s.revision!=revision or s.job!=Job.parse(fields(2)) or s.difficulty!=DIFFICULTY:
                raise ValueError("current mock job changed before submission")
            # Submitted candidate independently rehashed again from the current job.
            digest=share_digest(s.job.prepared(EXTRA1,EXTRA2,first["nonce"]))
            if digest.hex()!=first["digest"] or int.from_bytes(digest,"big")>share_target(s.difficulty,1):
                raise ValueError("final mock digest verification failed")
            try:
                result=s.call("mining.submit",s.job.submission(WORKER,EXTRA2,first["nonce"]))
                if type(result) is not bool:raise ValueError("invalid mock response")
            except (ValueError,OSError):
                if reply is not None:raise
                result=None
        finally:
            s.close();ready.set()
            try:client.shutdown(socket.SHUT_RDWR)
            except OSError:pass
            t.join(6)
            if t.is_alive():
                raise RuntimeError("mock server did not stop")
    if errors or len(submitted)!=1 or result is not reply:
        raise RuntimeError("mock exchange failed: "+("; ".join(errors) or "unexpected submission or acknowledgement count"))
    return {"attempted":scans*COUNT,"stale":stale,"submitted":1,"accepted":result is True,
            "rejected":result is False,"unknown":result is None,"submitted_nonce":first["nonce"]}


def run_suite(scanner,backend):
    # No retry across sessions; each is a separate synthetic fixture.
    accepted=exchange(scanner,backend,True,True)
    rejected=exchange(scanner,backend,False,False)
    unknown=exchange(scanner,backend,False,None)
    return {"mode":"local GPU mock-pool fixture","backend":backend,"public_network":False,
            "completed_target_nonces":sum(x["attempted"] for x in (accepted,rejected,unknown)),
            "stale_batches_discarded":sum(x["stale"] for x in (accepted,rejected,unknown)),
            "mock_shares_submitted":3,"mock_accepted":1,"mock_rejected":1,
            "mock_acknowledgement_unknown":1,"automatic_retries":0,
            "scenarios":[accepted,rejected,unknown]}
