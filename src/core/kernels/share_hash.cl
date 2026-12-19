// PrimMiner offline prepared-share reference kernel, OpenCL C 1.2.
// BLAKE2b follows RFC 7693; Keccak-f[1600] follows FIPS 202.
// Fixed offline digest and target-flag entry points; no pool or submission.
__constant ulong pm_iv[8]={
  0x6a09e667f3bcc908UL,0xbb67ae8584caa73bUL,0x3c6ef372fe94f82bUL,0xa54ff53a5f1d36f1UL,
  0x510e527fade682d1UL,0x9b05688c2b3e6c1fUL,0x1f83d9abfb41bd6bUL,0x5be0cd19137e2179UL};
__constant uchar pm_sigma[10][16]={
 {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15},{14,10,4,8,9,15,13,6,1,12,0,2,11,7,5,3},
 {11,8,12,0,5,2,15,13,10,14,3,6,7,1,9,4},{7,9,3,1,13,12,11,14,2,6,5,10,4,0,15,8},
 {9,0,5,7,2,4,10,15,14,1,11,12,6,8,3,13},{2,12,6,10,0,11,8,3,4,13,7,5,15,14,1,9},
 {12,5,1,15,14,13,4,10,0,7,6,3,9,2,8,11},{13,11,7,14,12,1,3,9,5,0,15,4,8,6,2,10},
 {6,15,14,9,11,3,0,8,12,2,13,7,1,4,10,5},{10,2,8,4,7,6,1,5,15,11,9,14,3,12,13,0}};
__constant ulong pm_rc[24]={
 0x0000000000000001UL,0x0000000000008082UL,0x800000000000808aUL,0x8000000080008000UL,
 0x000000000000808bUL,0x0000000080000001UL,0x8000000080008081UL,0x8000000000008009UL,
 0x000000000000008aUL,0x0000000000000088UL,0x0000000080008009UL,0x000000008000000aUL,
 0x000000008000808bUL,0x800000000000008bUL,0x8000000000008089UL,0x8000000000008003UL,
 0x8000000000008002UL,0x8000000000000080UL,0x000000000000800aUL,0x800000008000000aUL,
 0x8000000080008081UL,0x8000000000008080UL,0x0000000080000001UL,0x8000000080008008UL};
__constant uchar pm_rho[25]={0,1,62,28,27,36,44,6,55,20,3,10,43,25,39,41,45,15,21,8,18,2,61,56,14};

inline ulong pm_ror(ulong x,uint n){return (x>>n)|(x<<(64u-n));}
inline ulong pm_rol(ulong x,uint n){return n==0u?x:((x<<n)|(x>>(64u-n)));}
inline ulong pm_load64(const __private uchar* p){
    ulong v=0;
    for(uint j=0;j<8;++j)v|=((ulong)p[j])<<(8u*j);
    return v;
}
inline void pm_store64(__private uchar* p,ulong v){
    for(uint j=0;j<8;++j)p[j]=(uchar)(v>>(8u*j));
}
inline void pm_g(__private ulong* v,uint a,uint b,uint c,uint d,ulong x,ulong y){
    v[a]+=v[b]+x;v[d]=pm_ror(v[d]^v[a],32);v[c]+=v[d];v[b]=pm_ror(v[b]^v[c],24);
    v[a]+=v[b]+y;v[d]=pm_ror(v[d]^v[a],16);v[c]+=v[d];v[b]=pm_ror(v[b]^v[c],63);
}
// Both invocations hash exactly 128 bytes; BLAKE2b digest length is 32 or 64.
inline void pm_blake128(const __private uchar* input,uint outlen,__private uchar* out){
    ulong h[8],v[16],m[16];
    for(uint i=0;i<8;++i)h[i]=pm_iv[i];
    h[0]^=0x01010000UL|((ulong)outlen);
    for(uint i=0;i<16;++i)m[i]=pm_load64(input+8u*i);
    for(uint i=0;i<8;++i){v[i]=h[i];v[i+8]=pm_iv[i];}
    v[12]^=128UL;v[14]=~v[14];
    for(uint r=0;r<12;++r){
        __constant uchar* s=pm_sigma[r%10u];
        pm_g(v,0,4,8,12,m[s[0]],m[s[1]]);pm_g(v,1,5,9,13,m[s[2]],m[s[3]]);
        pm_g(v,2,6,10,14,m[s[4]],m[s[5]]);pm_g(v,3,7,11,15,m[s[6]],m[s[7]]);
        pm_g(v,0,5,10,15,m[s[8]],m[s[9]]);pm_g(v,1,6,11,12,m[s[10]],m[s[11]]);
        pm_g(v,2,7,8,13,m[s[12]],m[s[13]]);pm_g(v,3,4,9,14,m[s[14]],m[s[15]]);
    }
    for(uint i=0;i<outlen/8u;++i)pm_store64(out+8u*i,h[i]^v[i]^v[i+8]);
}
inline void pm_keccak(__private ulong* a){
    for(uint round=0;round<24;++round){
        ulong c[5],d[5],b[25];
        for(uint x=0;x<5;++x)c[x]=a[x]^a[x+5]^a[x+10]^a[x+15]^a[x+20];
        for(uint x=0;x<5;++x)d[x]=c[(x+4)%5]^pm_rol(c[(x+1)%5],1);
        for(uint y=0;y<5;++y)for(uint x=0;x<5;++x)a[x+5*y]^=d[x];
        for(uint y=0;y<5;++y)for(uint x=0;x<5;++x)b[y+5*((2*x+3*y)%5)]=pm_rol(a[x+5*y],pm_rho[x+5*y]);
        for(uint y=0;y<5;++y)for(uint x=0;x<5;++x)a[x+5*y]=b[x+5*y]^((~b[(x+1)%5+5*y])&b[(x+2)%5+5*y]);
        a[0]^=pm_rc[round];
    }
}
inline void pm_sha3_136(const __private uchar* input,__private uchar* out){
    ulong s[25];
    for(uint i=0;i<25;++i)s[i]=0;
    // SHA3-256 rate is 136 bytes. Full input block plus separate padded block.
    for(uint i=0;i<17;++i)s[i]=pm_load64(input+8u*i);
    pm_keccak(s);
    s[0]^=0x06UL;s[16]^=0x8000000000000000UL;
    pm_keccak(s);
    for(uint i=0;i<4;++i)pm_store64(out+8u*i,s[i]);
}
inline void pm_digest(const __global uchar* prepared,uint nonce,__private uchar* digest){
    uchar share[128],pad[32],right_input[136],combined[128];
    for(uint i=0;i<128;++i)share[i]=prepared[i];
    for(uint i=0;i<4;++i)share[i]=(uchar)(nonce>>(8u*i));
    for(uint i=0;i<32;++i)pad[i]=share[32+i]^share[64+i];
    pm_blake128(share,64,combined);
    for(uint i=0;i<32;++i)combined[64+i]=pad[i];
    for(uint i=0;i<128;++i)right_input[i]=share[i];
    for(uint i=0;i<8;++i)right_input[128+i]=pad[i];
    pm_sha3_136(right_input,combined+96);
    pm_blake128(combined,32,digest);
}
__kernel void primminer_share_fixture(const __global uchar* prepared,uint start,__global uchar* output){
    const size_t index=get_global_id(0);
    uchar digest[32];
    pm_digest(prepared,start+(uint)index,digest);
    for(uint i=0;i<32;++i)output[index*32u+i]=digest[i];
}
// Compare the complete raw digest in big-endian numeric order (inclusive).
// Every work-item writes exactly one flag, including non-candidates.
__kernel void primminer_target_fixture(const __global uchar* prepared,uint start,
                                      const __global uchar* target,__global uchar* flags){
    const size_t index=get_global_id(0);
    uchar digest[32],pass=1;
    pm_digest(prepared,start+(uint)index,digest);
    for(uint i=0;i<32;++i){
        if(digest[i]<target[i])break;
        if(digest[i]>target[i]){pass=0;break;}
    }
    flags[index]=pass;
}
