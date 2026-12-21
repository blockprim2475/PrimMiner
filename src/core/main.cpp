#include "pow.hpp"
#include "hardware.hpp"
#include "gpu_selfcheck.hpp"
#include "cpu_thermal.hpp"
#include <algorithm>
#include <iostream>
#include <iomanip>
#include <stdexcept>
#include <charconv>
#include <limits>
int main(int argc,char**argv){try{
 if(argc==2&&std::string(argv[1])=="cpu-thermal"){std::cout<<primminer::format_cpu_thermal(primminer::read_cpu_thermal());return 0;}
 if(argc==2&&std::string(argv[1])=="gpu-inventory"){std::cout<<primminer::format_gpu_inventory(primminer::discover_opencl_gpus());return 0;}
 const std::string command=argc>=2?argv[1]:"";
 const bool endurance=command=="gpu-monitored-300";
 const bool sustained=command=="gpu-monitored-60"||endurance;
 if(sustained&&(argc!=6||std::string(argv[5])!="--confirm-local-gpu"))
  throw std::invalid_argument("Usage: "+command+" INDEX INTENSITY WORKERS --confirm-local-gpu");
 if(sustained||(argc==3&&std::string(argv[1])=="gpu-telemetry")||((argc==5||argc==6||argc==7)&&std::string(argv[1])=="gpu-monitored-test")){
  auto parse=[](const char* arg){unsigned v=0;std::string s=arg;auto [end,ec]=std::from_chars(s.data(),s.data()+s.size(),v);if(ec!=std::errc{}||end!=s.data()+s.size())throw std::invalid_argument("Invalid unsigned integer");return v;};
  const auto index=parse(argv[2]);if(index<1||index>64)throw std::invalid_argument("GPU entry must be 1..64");
  if(argc==3){auto r=primminer::gpu_telemetry(index);std::cout<<"Read-only GPU telemetry: "<<r.device<<"\n"<<r.message<<"\n"<<primminer::format_telemetry(r.sample)<<"\n";
   const auto blocked=primminer::thermal_block(r.sample.temperature);
   std::cout<<(blocked.empty()&&r.matched?"Temperature check passed at sample time.":"Monitored test may not start: "+blocked)<<"\n";
   return r.matched?0:3;
  }
  const auto publish=[](unsigned n,double elapsed,const primminer::GpuTelemetry& sample){
   std::cout<<std::fixed<<std::setprecision(2)<<"GPU sample: "<<elapsed<<" s | "<<n<<" verified | "<<(elapsed>0?n/elapsed:0)<<" H/s | "<<primminer::format_telemetry(sample)<<"\n"<<std::flush;
  };
  auto r=sustained?primminer::gpu_monitored_sustained_test(index,parse(argv[3]),publish,parse(argv[4]),
   endurance?primminer::gpu_monitor_endurance_seconds:primminer::gpu_monitor_sustained_seconds):
   primminer::gpu_monitored_test(index,parse(argv[3]),parse(argv[4]),publish,
    argc>=6?parse(argv[5]):1,argc==7?parse(argv[6]):primminer::gpu_monitor_standard_hashes);
  std::cout<<"Monitored offline GPU test: "<<r.device<<"\n"<<r.message<<"\nVerified digests: "<<r.verified_hashes<<"\nVerified monitored digests: "<<r.verified_monitored_hashes<<"\n";
  if(r.state==primminer::GpuSelfcheckResult::State::Passed){
   std::cout<<std::fixed<<std::setprecision(2)<<"Verified monitored elapsed: "<<r.monitored_seconds<<" s\nVerified monitored rate: "<<r.verified_monitored_hashes/r.monitored_seconds<<" H/s\n"
    <<"Requested CPU verification workers: "<<r.monitored_requested_workers<<"\nEffective CPU verification workers: "<<r.monitored_verification_workers<<"\n"
    <<"Requested diagnostic duration: "<<r.monitored_requested_seconds<<" s\nDiagnostic hash cap: "<<r.monitored_hash_cap<<"\n"
    <<"Completed persistent batches: "<<r.monitored_batches<<"\nLargest batch: "<<r.monitored_largest_batch<<" digests\n"
    <<"Stop reason: "<<(r.monitored_hash_cap_reached?"Fixed diagnostic hash cap reached":"Duration reached")<<"\n"
    <<std::setprecision(6)<<"Persistent buffer + verifier setup: "<<r.persistent_setup_seconds<<" s (outside measured loop)\n"
    <<"Dispatch + read time: "<<r.monitored_dispatch_read_seconds<<" s\n"
    <<"Host enqueue time: "<<r.monitored_enqueue_seconds<<" s\n"
    <<"Blocking read + kernel wait time: "<<r.monitored_blocking_read_seconds<<" s (host elapsed, not transfer-only)\n"
    <<"CPU verification time: "<<r.monitored_cpu_verify_seconds<<" s\n"
    <<"Other measured loop time: "<<std::max(0.0,r.monitored_seconds-r.monitored_dispatch_read_seconds-r.monitored_cpu_verify_seconds)<<" s\n"
    <<std::setprecision(2)<<"Dispatch + read rate: "<<r.verified_monitored_hashes/r.monitored_dispatch_read_seconds<<" H/s (host elapsed, not kernel-only)\n"
    <<"CPU verification rate: "<<r.verified_monitored_hashes/r.monitored_cpu_verify_seconds<<" H/s\n"
    <<"CPU verification share of measured elapsed: "<<100.0*r.monitored_cpu_verify_seconds/r.monitored_seconds<<"%\n"
    <<"Telemetry samples: "<<r.monitored_telemetry_samples<<"\n"
    <<"Highest sampled GPU temperature: "<<r.monitored_highest_sampled_temperature<<" C (sampled, not a continuous peak)\n"
    <<"Bounded offline sample only; not sustained mining hashrate.\n";
  }
  return r.state==primminer::GpuSelfcheckResult::State::Passed?0:r.state==primminer::GpuSelfcheckResult::State::Unavailable?3:1;
 }
 if(argc==8&&std::string(argv[1])=="gpu-pilot-scan"){
  auto parse=[](const char* arg){std::uint32_t v=0;std::string s=arg;auto [end,ec]=std::from_chars(s.data(),s.data()+s.size(),v);if(ec!=std::errc{}||end!=s.data()+s.size())throw std::invalid_argument("Invalid GPU pilot integer");return v;};
  const auto index=parse(argv[2]),count=parse(argv[5]),start=parse(argv[6]);
  if(std::string(argv[7])!="--confirm-local-gpu")throw std::invalid_argument("Explicit --confirm-local-gpu is required");
  if(index<1||index>64||count<1||count>primminer::gpu_pilot_batch_max||
     std::uint64_t(start)+count>(std::uint64_t{1}<<32))throw std::invalid_argument("Invalid GPU pilot index or nonce range");
  if(std::string(argv[3]).size()!=472||std::string(argv[4]).size()!=64)throw std::invalid_argument("GPU pilot expects 236-byte node header and 32-byte target");
  auto raw=zeev::unhex(argv[3]);auto target_bytes=zeev::unhex(argv[4]);
  // Only the inspected node layout: zero nonce, upper time, tree/reserved and mask.
  auto zero=[&](unsigned a,unsigned b){return std::all_of(raw.begin()+a,raw.begin()+b,[](auto x){return x==0;});};
  if(!zero(0,4)||!zero(8,12)||!zero(44,76)||!zero(84,132)||!zero(204,236))
    throw std::invalid_argument("Unsupported GPU pilot header layout");
  auto work=zeev::prepare_node_header(raw);zeev::Hash target{};
  std::copy(target_bytes.begin(),target_bytes.end(),target.begin());
  auto r=primminer::gpu_pilot_scan(index,work,target,start,count);
  if(r.state!=primminer::GpuSelfcheckResult::State::Passed){std::cerr<<r.message<<'\n';return r.state==primminer::GpuSelfcheckResult::State::Unavailable?3:1;}
  std::cout<<"{\"backend\":\"OpenCL GPU\",\"start\":"<<start<<",\"attempted\":"<<r.target_attempted
           <<",\"verified_digests\":"<<r.verified_hashes<<",\"preflight_flags\":"<<r.target_preflight_flags
           <<",\"verified_flags\":"<<r.target_attempted<<",\"candidate_count\":"<<r.target_verified_candidates<<",\"nonce\":";
  if(r.mock_candidates.empty())std::cout<<"null";
  else std::cout<<r.mock_candidates.front().first<<",\"digest\":\""<<zeev::hex(r.mock_candidates.front().second)<<"\"";
  std::cout<<"}\n";return 0;
 }
 if(argc==4&&std::string(argv[1])=="gpu-mock-scan"){
  auto parse=[](const char* arg){unsigned v=0;std::string s=arg;auto [end,ec]=std::from_chars(s.data(),s.data()+s.size(),v);if(ec!=std::errc{}||end!=s.data()+s.size())throw std::invalid_argument("Invalid mock scan argument");return v;};
  const auto index=parse(argv[2]),job=parse(argv[3]);
  if(index<1||index>64||job<1||job>2)throw std::invalid_argument("GPU entry must be 1..64, mock job 1 or 2");
  auto r=primminer::gpu_mock_scan(index,job);
  if(r.state!=primminer::GpuSelfcheckResult::State::Passed){std::cerr<<r.message<<'\n';return r.state==primminer::GpuSelfcheckResult::State::Unavailable?3:1;}
  std::cout<<"{\"backend\":\"OpenCL GPU\",\"job\":"<<job<<",\"attempted\":"<<r.target_attempted
           <<",\"verified_digests\":"<<r.verified_hashes<<",\"preflight_flags\":"<<r.target_preflight_flags<<",\"candidates\":[";
  bool first=true;
  for(const auto& c:r.mock_candidates){
   if(!first)std::cout<<',';first=false;
   std::cout<<"{\"nonce\":"<<c.first<<",\"digest\":\""<<zeev::hex(c.second)<<"\"}";
  }
  std::cout<<"]}\n";return 0;
 }
 if(argc==3&&std::string(argv[1])=="gpu-target-fixture"){
  unsigned index=0;std::string arg=argv[2];auto [end,ec]=std::from_chars(arg.data(),arg.data()+arg.size(),index);
  if(ec!=std::errc{}||end!=arg.data()+arg.size()||index<1||index>64)throw std::invalid_argument("GPU entry must be 1..64");
  auto r=primminer::gpu_target_fixture(index);
  std::cout<<"Offline GPU target search: "<<r.device<<"\n"<<r.message<<"\nVerified digests: "<<r.verified_hashes<<"\n";
  if(r.state==primminer::GpuSelfcheckResult::State::Passed){
   std::cout<<"Target preflight flags: "<<r.target_preflight_flags<<"\n"
    <<"Completed target nonces: "<<r.target_attempted<<"\n"
    <<"Expected and CPU-verified candidates: "<<r.target_verified_candidates<<"\n"
    <<"Candidate flags matched known-answer fixture; no accepted or rejected pool shares.\n"
    <<std::fixed<<std::setprecision(6)<<"Dispatch + read seconds: "<<r.target_dispatch_read_seconds<<"\n"
    <<"Target search elapsed seconds: "<<r.target_elapsed_seconds<<"\n"
    <<std::setprecision(2)<<"Bounded target search rate: "<<r.target_attempted/r.target_elapsed_seconds<<" H/s\n"
    <<"Bounded offline sample only; not sustained mining hashrate.\n";
  }
  return r.state==primminer::GpuSelfcheckResult::State::Passed?0:r.state==primminer::GpuSelfcheckResult::State::Unavailable?3:1;
 }
 if(argc==3&&(std::string(argv[1])=="gpu-selfcheck"||std::string(argv[1])=="gpu-benchmark")){
  unsigned index=0;std::string arg=argv[2];auto [end,ec]=std::from_chars(arg.data(),arg.data()+arg.size(),index);
  if(ec!=std::errc{}||end!=arg.data()+arg.size()||index<1||index>64)throw std::invalid_argument("GPU entry must be 1..64");
  const bool benchmark=std::string(argv[1])=="gpu-benchmark";
  auto r=benchmark?primminer::gpu_benchmark(index):primminer::gpu_selfcheck(index);
  std::cout<<(benchmark?"Offline GPU benchmark (entry ":"Offline GPU self-check (entry ")<<index<<"): "<<r.device<<"\n"<<r.message<<"\nVerified digests: "<<r.verified_hashes<<"\n";
  if(benchmark){
   std::cout<<"Verified benchmark digests: "<<r.verified_benchmark_hashes<<"\n";
   if(r.state==primminer::GpuSelfcheckResult::State::Passed){
    std::cout<<std::fixed<<std::setprecision(6)<<"Dispatch + read seconds: "<<r.dispatch_read_seconds
             <<"\nVerified benchmark elapsed seconds: "<<r.benchmark_wall_seconds<<std::setprecision(2)
             <<"\nBatch dispatch + read rate: "<<r.verified_benchmark_hashes/r.dispatch_read_seconds<<" H/s"
             <<"\nVerified end-to-end rate: "<<r.verified_benchmark_hashes/r.benchmark_wall_seconds<<" H/s\n";
    std::cout<<"Bounded offline sample only; not sustained mining hashrate.\n";
   }
  }
  return r.state==primminer::GpuSelfcheckResult::State::Passed?0:r.state==primminer::GpuSelfcheckResult::State::Unavailable?3:1;
 }
 if(argc==2&&std::string(argv[1])=="benchmark"){auto b=zeev::benchmark();std::cout<<"Offline CPU benchmark: "<<b.hashes_per_second<<" H/s ("<<b.hashes<<" hashes); no rewards or network traffic\n";return 0;}
 if(argc==5&&std::string(argv[1])=="cpu-test"){
  auto parse=[](const char* arg){std::uint32_t n=0;std::string v=arg;auto [end,ec]=std::from_chars(v.data(),v.data()+v.size(),n);if(ec!=std::errc{}||end!=v.data()+v.size())throw std::invalid_argument("invalid integer argument");return n;};
  zeev::CpuSessionControl control;
  auto r=zeev::run_cpu_session(control,parse(argv[3]),parse(argv[2]),parse(argv[4]));
  std::cout<<"Offline CPU test: "<<r.hashes<<" hashes, "<<r.workers<<" workers, "<<r.hashes/r.elapsed_seconds<<" H/s; no network or rewards\n";return 0;
 }
 if(argc==7&&std::string(argv[1])=="scan-node-parallel"){
  auto work=zeev::prepare_node_header(zeev::unhex(argv[2]));
  auto target_bytes=zeev::unhex(argv[3]);if(target_bytes.size()!=32)throw std::invalid_argument("target must be 32 bytes");
  zeev::Hash target{};std::copy(target_bytes.begin(),target_bytes.end(),target.begin());
  auto parse=[](const char* arg){std::uint32_t n=0;std::string v=arg;auto [end,ec]=std::from_chars(v.data(),v.data()+v.size(),n);if(ec!=std::errc{}||end!=v.data()+v.size())throw std::invalid_argument("invalid integer argument");return n;};
  auto count=parse(argv[4]),start=parse(argv[5]),workers=parse(argv[6]);
  auto result=zeev::scan_prepared_parallel(work,target,start,count,workers);
  std::cout<<"{\"nonce\":";
  if(result.nonce)std::cout<<*result.nonce<<",\"digest\":\""<<zeev::hex(result.digest)<<"\"";
  else std::cout<<"null";
  std::cout<<",\"attempted\":"<<result.attempted<<",\"workers\":"<<result.workers
           <<",\"elapsed_seconds\":"<<result.elapsed_seconds
           <<",\"hashes_per_second\":"<<result.attempted/result.elapsed_seconds<<"}\n";
  return 0;
 }
 if((argc==5||argc==6)&&std::string(argv[1])=="scan-node"){
  auto w=zeev::prepare_node_header(zeev::unhex(argv[2]));auto target=zeev::unhex(argv[3]);if(target.size()!=32)throw std::invalid_argument("target must be 32 bytes");
  unsigned limit=0;std::string n=argv[4];auto [end,ec]=std::from_chars(n.data(),n.data()+n.size(),limit);if(ec!=std::errc{}||end!=n.data()+n.size()||limit<1||limit>50000)throw std::invalid_argument("scan limit 1..50000");
  std::uint32_t start=0; if(argc==6){std::string v=argv[5];auto [e,c]=std::from_chars(v.data(),v.data()+v.size(),start);if(c!=std::errc{}||e!=v.data()+v.size())throw std::invalid_argument("invalid start nonce");} if(std::uint64_t(start)+limit>std::uint64_t(std::numeric_limits<std::uint32_t>::max())+1)throw std::invalid_argument("nonce range wraps");
  for(unsigned i=0;i<limit;++i){const auto nonce=start+i;zeev::set_nonce(w,nonce);auto h=zeev::share_hash(w,zeev::WorkFormat::ZeevPreparedCommit);if(!std::lexicographical_compare(target.begin(),target.end(),h.begin(),h.end())){std::cout<<"{\"nonce\":"<<nonce<<",\"digest\":\""<<zeev::hex(h)<<"\",\"attempted\":"<<i+1<<"}\n";return 0;}}
  std::cout<<"{\"nonce\":null,\"attempted\":"<<limit<<"}\n";return 0;
 }
 if(argc==3){std::string cmd=argv[1];auto b=zeev::unhex(argv[2]);zeev::Work w{};if(cmd=="node-share")w=zeev::prepare_node_header(b);else if(cmd=="prepared-share"||cmd=="handshake-share"){if(b.size()!=w.size())throw std::invalid_argument("work must be 256 bytes");std::copy(b.begin(),b.end(),w.begin());}else throw std::invalid_argument("unknown command");auto h=zeev::share_hash(w,cmd=="handshake-share"?zeev::WorkFormat::HandshakeMaskHash:zeev::WorkFormat::ZeevPreparedCommit);std::cout<<zeev::hex(h)<<'\n';return 0;}
 std::cout<<"PrimMiner 0.4.14-alpha — offline only\nUsage: primminer-cli cpu-thermal | gpu-inventory | gpu-selfcheck INDEX | gpu-benchmark INDEX | gpu-target-fixture INDEX | gpu-mock-scan INDEX JOB | gpu-pilot-scan INDEX HEADER TARGET COUNT START --confirm-local-gpu | gpu-telemetry INDEX | gpu-monitored-test INDEX SECONDS INTENSITY [WORKERS [HASH_CAP]] | gpu-monitored-60 INDEX INTENSITY WORKERS --confirm-local-gpu | gpu-monitored-300 INDEX INTENSITY WORKERS --confirm-local-gpu | benchmark | cpu-test SECONDS WORKERS MAX_HASHES | prepared-share HEX | handshake-share HEX | node-share HEX | scan-node HEX TARGET LIMIT [START] | scan-node-parallel HEX TARGET LIMIT START WORKERS\n";return argc==1?0:2;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
