#include "pow.hpp"
#include <iostream>
#include <stdexcept>
using namespace zeev;
void require(bool condition,const char* msg){if(!condition)throw std::runtime_error(msg);}
int main(){try{Work w{};
require(hex(share_hash(w,WorkFormat::ZeevPreparedCommit))=="f01c70abc70d3fa43240433e3bfef0c784f6ca81246536cc3699dd0988da8d27","zero prepared");
for(unsigned i=0;i<w.size();++i)w[i]=static_cast<unsigned char>(i);
require(hex(share_hash(w,WorkFormat::ZeevPreparedCommit))=="5f05d470824ffd137d738f9c1188ede5eddf4b8cfa97a357db93df72db7a889f","pattern prepared");
require(hex(share_hash(w,WorkFormat::HandshakeMaskHash))=="58e0820afddacb72f44c965083dc5ea4021e5d0cc3717c53e4d50039e41674ad","pattern handshake");
Bytes raw(236);for(unsigned i=0;i<raw.size();++i)raw[i]=static_cast<unsigned char>(i);
require(hex(prepare_node_header(raw))=="000102030405060708090a0b20202020202020202020202020202020202020200c0d0e0f101112131415161718191a1b1c1d1e1f202122232425262728292a2b2c2d2e2f303132333435363738393a3b3c3d3e3f404142434445464748494a4bf288f1738a8923c847573f92739999eb0d33d543a8cf78c8af44f2cfabd3ac8b4c4d4e4f505152535455565758595a5b5c5d5e5f606162636465666768696a6b6c6d6e6f707172737475767778797a7b7c7d7e7f808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9fa0a1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebfc0c1c2c3c4c5c6c7c8c9cacb","node serialization");
require(hex(share_hash(prepare_node_header(raw),WorkFormat::ZeevPreparedCommit))=="d68edacf0f6b01d2c0d8ae07a1b64cadcd7657ec33e03dfb7d03499202ba7af6","node digest");
require(hex(blake2b(Bytes{},32))=="0e5751c026e543b2e8ab2eb06099daa1d1e5df47778f7787faab45cdf12fe3a8","BLAKE2b empty");
require(hex(blake2b(Bytes(128,0xab),64))=="4daa2fbce753f4a1c1662d050235c8ee0cad24688226ae169db6626956a84c81a32a9aa0d55c6c1445ef869203b99fc0bdc7b92216b3125e58443677c66a9c02","BLAKE2b full block");
set_nonce(w,0x12345678);require(w[0]==0x78&&w[3]==0x12,"nonce little endian");
bool rejected=false;try{prepare_node_header(Bytes(235));}catch(const std::invalid_argument&){rejected=true;}require(rejected,"reject bad header size");
rejected=false;try{unhex("zz");}catch(const std::invalid_argument&){rejected=true;}require(rejected,"reject malformed hex");
auto r=benchmark(120);require(r.hashes==120&&r.hashes_per_second>0&&!r.samples.empty(),"bounded benchmark");
std::cout<<"All offline reference checks passed\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
