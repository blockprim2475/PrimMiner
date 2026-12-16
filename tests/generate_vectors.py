"""Independent synthetic reference vectors, no dependencies beyond Python."""
import hashlib

def b(data, size=32):
    return hashlib.blake2b(data, digest_size=size).digest()

def raw_share(work, handshake=False):
    share = work[:128]
    pad = bytes(a ^ c for a, c in zip(work[32:64], work[64:96]))
    if handshake:
        share = share[:96] + b(b(work[128:]) + work[96:128])
    return b(b(share, 64) + pad + hashlib.sha3_256(share + pad[:8]).digest())

def prepare(raw):
    pad = bytes(a ^ c for a, c in zip(raw[12:44], raw[44:76]))
    return raw[:12] + pad[:20] + raw[12:76] + b(b(raw[76:204]) + b(raw[12:44] + bytes(32))) + raw[76:204]

if __name__ == '__main__':
    for w, flag in [(bytes(256), False), (bytes(range(256)), False), (bytes(range(256)), True), (prepare(bytes(range(236))), False)]:
        print(raw_share(w, flag).hex())
