"""Explicit one-share GPU diagnostic. No automatic network access or fallback.
The production adapter uses a single bounded native OpenCL process per batch.
The socketpair fixture exercises the very same session code without a pool.
"""
import json
import socket
import subprocess
import sys
import threading
import time
from pathlib import Path
from stratum import Job, Session, run_core, share_digest, share_target
from gpu_mock_pool import EXTRA1, EXTRA2, WORKER, DIFFICULTY, COUNT, fields, expected_candidates

HASH_CAP=8192
BATCH_MAX=2048
BATCH_CAP=8
SESSION_SECONDS=30
NATIVE_SECONDS=12


def gpu_scanner(core,index):
    core=Path(core).resolve()
    if not core.is_file() or type(index) is not int or not 1<=index<=64:
        raise ValueError("valid local primminer-cli and GPU entry 1..64 required")
    def scan(raw,target,start,count,timeout):
        print(f"Running bounded GPU pilot batch ({count} nonces)...",file=sys.stderr,flush=True)
        r=run_core([str(core),"gpu-pilot-scan",str(index),raw.hex(),
                    target.to_bytes(32,"big").hex(),str(count),str(start),"--confirm-local-gpu"],
                   capture_output=True,text=True,timeout=timeout)
        if r.returncode:
            raise RuntimeError("GPU pilot blocked or failed: "+r.stderr.strip()[:512])
        if len(r.stdout)>4096:
            raise ValueError("oversized GPU scan response")
        return json.loads(r.stdout)
    return scan


def verify_scan(reply,backend,job,extra1,extra2,target,start,count):
    fields_expected={"start":start,"attempted":count,"verified_digests":68,
                     "preflight_flags":51,"verified_flags":count}
    if not isinstance(reply,dict) or reply.get("backend")!=backend:
        raise ValueError("unexpected scan backend")
    if any(type(reply.get(k)) is not int or reply[k]!=v for k,v in fields_expected.items()):
        raise ValueError("invalid or incomplete GPU scan response")
    n,hits=reply.get("nonce"),reply.get("candidate_count")
    if type(hits) is not int or not 0<=hits<=count:
        raise ValueError("invalid GPU candidate count")
    if hits==0:
        if "nonce" not in reply or n is not None or "digest" in reply:
            raise ValueError("unexpected GPU candidate")
        return None
    if type(n) is not int or not start<=n<start+count:
        raise ValueError("GPU candidate outside current batch")
    digest=share_digest(job.prepared(extra1,extra2,n))
    if digest.hex()!=reply.get("digest") or int.from_bytes(digest,"big")>target:
        raise ValueError("GPU/Python candidate verification mismatch")
    return n,digest.hex()


def run_bounded(session,worker,scanner,multiplier=1,limit=HASH_CAP,batch=BATCH_MAX,
                extra2=bytes(4),backend="OpenCL GPU"):
    if not session.authorized or session.extra1 is None:
        raise ValueError("not authorized")
    if (type(limit) is not int or not 1<=limit<=HASH_CAP or
        type(batch) is not int or not 1<=batch<=BATCH_MAX or len(extra2)!=4):
        raise ValueError("invalid bounded GPU pilot budget")
    share_target(1,multiplier)
    started=time.monotonic()
    deadline=started+SESSION_SECONDS
    attempted=discarded=batches=0
    offsets={}
    submission_started=False
    more={}
    def report(reason,ack="not submitted",**more):
        return dict(backend=backend,attempted=attempted,batches=batches,
                    discarded_batches=discarded,submitted=ack!="not submitted",
                    accepted=True if ack=="accepted" else False if ack=="rejected" else None,
                    acknowledgement=ack,automatic_retries=0,elapsed_seconds=round(time.monotonic()-started,3),
                    reason=reason,**more)
    try:
        session.wait_job(deadline)
        while attempted<limit and batches<BATCH_CAP and time.monotonic()<deadline:
            session.drain_notifications(deadline)
            remaining=deadline-time.monotonic()
            if remaining<=0:break
            job,diff,revision=session.job,session.difficulty,session.revision
            start=offsets.get(job,0)
            count=min(batch,limit-attempted,(1<<32)-start)
            if count<=0:return report("nonce space exhausted")
            target=share_target(diff,multiplier)
            raw=job.node_header(session.extra1,extra2,0)
            try:
                reply=scanner(raw,target,start,count,min(NATIVE_SECONDS,remaining))
            except subprocess.TimeoutExpired:
                # An incomplete native scan has no verified progress.
                return report("native scan timed out; no share submitted")
            candidate=verify_scan(reply,backend,job,session.extra1,extra2,target,start,count)
            attempted+=count;batches+=1;offsets[job]=start+count
            # A batch completed after the deadline can be counted only after
            # verification, but must not enter another wait or submit.
            if time.monotonic()>=deadline:return report("deadline reached before submission")
            session.drain_notifications(deadline)
            if session.revision!=revision:
                discarded+=1;continue
            if candidate is None:continue
            # Re-check before submission, including queued difficulty changes.
            n,digest=candidate
            session.drain_notifications(deadline)
            if session.revision!=revision:
                discarded+=1;continue
            if time.monotonic()>=deadline:return report("deadline reached before submission")
            # From this point a send could have occurred, even if the call
            # raises before the response. Treat interruptions conservatively.
            more=dict(nonce=f"{n:08x}",digest=digest)
            submission_started=True
            try:
                result=session.call("mining.submit",job.submission(worker,extra2,n),deadline=deadline)
            except (OSError,ValueError):
                return report("submission not confirmed; do not retry",ack="unknown",**more)
            if type(result) is not bool:
                return report("invalid acknowledgement; do not retry",ack="unknown",**more)
            return report("pool accepted share" if result else "pool rejected share",
                          ack="accepted" if result else "rejected",**more)
        return report("bounded budget or deadline reached without a candidate")
    except KeyboardInterrupt:
        if submission_started:
            return report("submission interrupted; outcome unknown; do not retry",ack="unknown",**more)
        return report("cancelled before submission; no share submitted")
    except TimeoutError:
        # Timeout before calling mining.submit (initial job or notification
        # wait). Inside the call, OSError is already classified as unknown.
        if submission_started:
            return report("submission timed out; outcome unknown; do not retry",ack="unknown",**more)
        return report("pool wait timed out; no share submitted")


def private_exchange(scanner,backend,replace,reply):
    """The same variable-work pilot over private socketpairs; fixed fixtures only."""
    ready=threading.Event()
    replaced=threading.Event()
    errors=[]
    submissions=[]
    client,server=socket.socketpair()
    with client,server:
        def pool():
            try:
                server.settimeout(35)
                with server.makefile("rwb") as wire:
                    def recv(method):
                        raw=wire.readline(65537)
                        if not raw or len(raw)>65536:raise ValueError("missing or oversized request")
                        msg=json.loads(raw)
                        if msg.get("method")!=method or type(msg.get("id")) is not int:
                            raise ValueError("unexpected request")
                        return msg
                    def send(msg):
                        wire.write((json.dumps(msg)+"\n").encode());wire.flush()
                    def answer(req,value):
                        send({"id":req["id"],"result":value,"error":None})
                    answer(recv("mining.subscribe"),[[],EXTRA1.hex(),4])
                    send({"id":None,"method":"mining.set_difficulty","params":[DIFFICULTY]})
                    send({"id":None,"method":"mining.notify","params":fields(1 if replace else 2)})
                    req=recv("mining.authorize")
                    if req["params"]!=[WORKER,""]:raise ValueError("invalid synthetic authorization")
                    answer(req,True)
                    if replace:
                        if not ready.wait(15):raise TimeoutError("scan not started")
                        send({"id":None,"method":"mining.notify","params":fields(2)})
                        replaced.set()
                    req=recv("mining.submit")
                    expected=expected_candidates(2)[0]["nonce"]
                    if req["params"]!=Job.parse(fields(2)).submission(WORKER,EXTRA2,expected):
                        raise ValueError("stale or unexpected candidate")
                    submissions.append(req["params"])
                    if reply is None:
                        server.shutdown(socket.SHUT_RDWR)
                    else:
                        answer(req,reply)
                        if wire.read(1)!=b"":raise ValueError("unexpected extra submission")
            except Exception as exc:
                errors.append(str(exc));replaced.set()
        t=threading.Thread(target=pool,daemon=True);t.start()
        s=Session(client)
        calls=0
        def wrapped(*args):
            nonlocal calls
            calls+=1
            if replace and calls==1:ready.set()
            value=scanner(*args)
            if replace and calls==1 and not replaced.wait(5):
                raise TimeoutError("mock update not delivered")
            return value
        try:
            s.subscribe();s.authorize(WORKER)
            result=run_bounded(s,WORKER,wrapped,limit=COUNT*(2 if replace else 1),batch=COUNT,
                               extra2=EXTRA2,backend=backend)
        finally:
            s.close();ready.set()
            try:client.shutdown(socket.SHUT_RDWR)
            except OSError:pass
            t.join(6)
            if t.is_alive():raise RuntimeError("local pool did not stop")
    expected="unknown" if reply is None else "accepted" if reply else "rejected"
    if (errors or len(submissions)!=1 or result["acknowledgement"]!=expected or
        result["attempted"]!=COUNT*(2 if replace else 1) or
        result["discarded_batches"]!=int(replace) or result.get("nonce")!="00000027"):
        raise RuntimeError("local variable-job pilot failed: "+("; ".join(errors) or str(result)))
    return result


def run_private_suite(scanner,backend="OpenCL GPU"):
    scenarios=[private_exchange(scanner,backend,True,True),private_exchange(scanner,backend,False,False),
               private_exchange(scanner,backend,False,None)]
    return {"mode":"local variable-job GPU pilot fixture","backend":backend,"public_network":False,
            "completed_target_nonces":sum(x["attempted"] for x in scenarios),
            "stale_batches_discarded":sum(x["discarded_batches"] for x in scenarios),
            "mock_shares_submitted":sum(x["submitted"] for x in scenarios),
            "mock_accepted":sum(x["acknowledgement"]=="accepted" for x in scenarios),
            "mock_rejected":sum(x["acknowledgement"]=="rejected" for x in scenarios),
            "mock_acknowledgement_unknown":sum(x["acknowledgement"]=="unknown" for x in scenarios),
            "automatic_retries":0,"scenarios":scenarios}
