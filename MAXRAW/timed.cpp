#include "common.hpp"
#include <cstring>
#include <thread>
#include <chrono>
#include <iostream>
#include <cstdlib>
#include <stdexcept>
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <charconv>
#include <limits>
#include <csignal>
namespace cs {
namespace {
volatile std::sig_atomic_t interrupted=0;
void on_signal(int){interrupted=1;}
using Payload=std::array<uint8_t,MaxPayload>;
struct State {
 unsigned seq=0,received=0; uint64_t t0=0; bool sent=false,attempted=false,done=false,order_error=false;
 std::array<uint64_t,MaxNodes> fragments{};
 std::array<Payload,MaxNodes> data{};
 void reset(unsigned s,uint64_t t){seq=s;t0=t;received=0;sent=attempted=done=order_error=false;fragments.fill(0);}
};
}
void timed_run(const Config& c,Network& net){
 std::signal(SIGINT,on_signal);std::signal(SIGTERM,on_signal);std::signal(SIGHUP,on_signal);
 auto envnum=[](const char* key,unsigned def,unsigned max){const char* v=std::getenv(key);if(!v)return def;unsigned n=0;const char* e=v+std::strlen(v);auto r=std::from_chars(v,e,n);if(r.ec!=std::errc{}||r.ptr!=e||!n||n>max)throw std::runtime_error(std::string("invalid ")+key);return n;};
 const unsigned seconds=envnum("CS_SECONDS",600,600);
 const std::string mode=std::getenv("CS_ORDER")?std::getenv("CS_ORDER"):"sequential";
 if(mode!="sequential")throw std::runtime_error("STRICT permits only sequential 1->2->3");
 if(c.nodes!=3)throw std::runtime_error("STRICT requires exactly three nodes");
 // Bound memory, not target cycle count. For 1GbE and 1000B x3, 32MiB exceeds the theoretical 600s cycle count.
 const unsigned capacity=envnum("CS_EVIDENCE_MIB",c.local?128:32,256)*1024u*1024u;
 if(c.lock_memory||c.rt_priority||c.gap_us)throw std::runtime_error("timed mode requires no mlockall, RT or artificial gaps");
 const unsigned progress=envnum("CS_PROGRESS_SECONDS",5,600);
 constexpr unsigned Stop=0x80000000u;
 constexpr uint64_t GoalNs=120000;
 const unsigned work_rounds=envnum("CS_WORK_ROUNDS",1,1000);
 // One byte per attempted sequence, fully allocated and touched before READY.
 // No disk I/O or growing vector in the timed loop.
 std::vector<uint8_t> evidence(capacity,0);
 std::vector<uint8_t> completion(c.id==1?capacity:0,255);
 bool control_ok=false;
 std::ofstream output(c.output,std::ios::binary);if(!output)throw std::runtime_error("cannot open evidence");
 struct Stats {uint64_t n=0,sum=0,lo=UINT64_MAX,hi=0;void add(uint64_t v){++n;sum+=v;lo=std::min(lo,v);hi=std::max(hi,v);}};
 struct Bucket {uint64_t attempts=0,valid=0,failed=0,late=0,goal_late=0,sent=0,finished=0;Stats metric[4];};
 constexpr unsigned HistBins=1001;
 std::array<std::array<uint64_t,HistBins>,4> hist{};
 uint64_t datagrams=0,order_errors=0,work_digest=0; Stats last3,first2,delta23,wait_prior;
 uint64_t missed=0,send_failed=0;
 std::array<Bucket,10> minutes{};Bucket total;unsigned logged=0;uint64_t tail=0;
 auto record=[&](const Row& r,unsigned m){bool good=r.sent&&r.complete&&r.valid;bool late=good&&r.cycle_ns>int64_t(DeadlineNs);bool fail=!good||(c.id==1&&late); bool goal_late=good&&r.cycle_ns>int64_t(GoalNs);
  auto add=[&](Bucket& b){++b.attempts;b.valid+=good;b.failed+=fail;b.late+=late;b.goal_late+=goal_late;b.sent+=r.sent;if(good){b.metric[0].add(r.send_ns);b.metric[1].add(r.exchange_ns);b.metric[2].add(r.processing_ns);b.metric[3].add(r.cycle_ns);}};
  add(total);if(c.id==1)add(minutes[m]);
  missed+=!good;send_failed+=!r.sent;
  if(good&&c.id==1){last3.add(r.last_ns);if(r.peer2_ns>=0&&r.last_ns>=r.peer2_ns){first2.add(r.peer2_ns);delta23.add(r.last_ns-r.peer2_ns);}}
  if(good&&c.id!=1&&r.prior_ns>=0)wait_prior.add(r.prior_ns);
  if(good){const int64_t v[]={r.send_ns,r.exchange_ns,r.processing_ns,r.cycle_ns};for(unsigned i=0;i<4;++i)++hist[i][std::min<uint64_t>(HistBins-1,uint64_t(v[i])/1000)];}
  // One byte per sequence: bit0=valid, bit1=sent, bit2=deadline failure (PC1), bit3=valid but >120us, high nibble=minute of start (PC1).
  const unsigned flags=unsigned(good)|unsigned(r.sent)*2|unsigned(fail)*4|unsigned(goal_late)*8|(m<<4);
  if(logged>=capacity)throw std::runtime_error("evidence capacity exceeded");
  evidence[logged++]=static_cast<uint8_t>(flags);
 };
 State st;
 std::array<Payload,MaxNodes> expected{};
 for(unsigned i=0;i<c.nodes;++i)for(unsigned j=0;j<c.size;++j)expected[i][j]=uint8_t((i*71+j*13+17)&255);
 std::array<uint8_t,Header+Chunk> rx{};
 const unsigned count=parts(c.size);
 std::array<std::array<uint8_t,Header+Chunk>,(MaxPayload+Chunk-1)/Chunk> tx{};
 std::array<unsigned,(MaxPayload+Chunk-1)/Chunk> lengths{};
 for(unsigned k=0;k<count;++k)lengths[k]=encode(tx[k].data(),c,0,k,expected[c.id-1].data());
 const unsigned self=1u<<(c.id-1),all=(1u<<c.nodes)-1,prior=self-1;
 const uint64_t full=(1ull<<count)-1;
 auto send=[&](Row& r){st.attempted=true; const auto start=now_ns();if(c.id!=1)r.prior_ns=static_cast<int64_t>(start-st.t0);bool ok=true;
  for(unsigned k=0;k<count;++k){set_packet_sequence(tx[k].data(),st.seq);if(!net.send_packet(tx[k].data(),lengths[k])){ok=false;break;}++datagrams;}
  r.send_ns=static_cast<int64_t>(now_ns()-start);r.sent=st.sent=ok;
 };
 auto accept=[&](const Packet& p,Row& r,uint64_t t){const unsigned idx=p.id-1,bit=1u<<idx;const uint64_t flag=1ull<<p.part;
  if(st.fragments[idx]&flag)return;
  std::memcpy(st.data[idx].data()+p.part*Chunk,p.data,p.length);st.fragments[idx]|=flag;
  if(st.fragments[idx]==full){
   if(c.id==1&&p.id==2)r.peer2_ns=static_cast<int64_t>(t-st.t0);
   if(c.id==1&&p.id==3){r.last_ns=static_cast<int64_t>(t-st.t0);if(!(st.received&2u)){st.order_error=true;++order_errors;}}
   st.received|=bit;r.received=st.received;
  }
 };
 auto finish=[&](Row& r){const auto t1=now_ns();r.exchange_ns=static_cast<int64_t>(t1-st.t0);bool ok=!st.order_error;
  uint64_t sum=0;
  for(unsigned i=0;i<c.nodes;++i)if(i+1!=c.id)ok=(std::memcmp(st.data[i].data(),expected[i].data(),c.size)==0)&&ok;
  // Separate actual synthetic arithmetic on every received block, after exchange.
  for(unsigned round=0;round<work_rounds;++round){
   uint64_t partial=0;
   for(unsigned i=0;i<c.nodes;++i)if(i+1!=c.id){unsigned j=0;
    for(;j+8<=c.size;j+=8){uint64_t v;std::memcpy(&v,st.data[i].data()+j,8);partial+=v;}
    for(;j<c.size;++j)partial+=st.data[i][j];
   }
   sum=(sum<<1)|(sum>>63);sum+=partial+round;
  }
  work_digest+=sum^st.seq;
  const auto t2=now_ns();r.processing_ns=static_cast<int64_t>(t2-t1);r.cycle_ns=static_cast<int64_t>(t2-st.t0);r.complete=true;r.valid=ok;st.done=true;
 };
 auto receive=[&](Packet& p){const int n=net.receive_packet(rx.data(),rx.size());return n>0&&decode(rx.data(),unsigned(n),p)&&p.run==c.run&&p.nodes==c.nodes&&p.size==c.size&&p.id!=c.id&&p.kind==Data&&(p.seq<Stop||(c.id!=1&&p.id==1&&(p.seq&Stop)));};
 std::cout<<"META run="<<c.run<<" nodes="<<c.nodes<<" id="<<c.id<<" seconds="<<seconds<<" size="<<c.size<<" local="<<c.local<<" capacity="<<capacity<<" order="<<mode<<"\nWORK_ROUNDS "<<work_rounds<<"\nREADY node "<<c.id<<std::endl;
 if(c.id==1){
  const uint64_t start=now_ns(),end=start+uint64_t(seconds)*1000000000ull;
  unsigned used=0,reported=0;
  for(unsigned seq=1;seq<=capacity;++seq){const auto before=now_ns();if(before>=end||interrupted)break;
   const unsigned tick=(before-start)/(uint64_t(progress)*1000000000ull);
   if(tick>reported){std::cout<<"ELAPSED "<<tick*progress<<" s | attempts "<<total.attempts<<" | valid "<<total.valid<<" | failed "<<total.failed<<std::endl;reported=tick;}
   const auto t=now_ns();if(t>=end)break;const unsigned minute=(t-start)/60000000000ull;
   Row r;st.reset(seq,t);send(r);
   const auto deadline=st.t0+uint64_t(c.timeout_us)*1000;
   while(st.sent&&!st.done&&!interrupted&&now_ns()<deadline){for(unsigned attempt=0;attempt<c.spin_batch;++attempt){Packet p{};if(!receive(p)||p.seq!=seq)continue;const auto t=now_ns();if(t>=deadline)break;accept(p,r,t);
    if((st.received|self)==all){finish(r);break;}}}
   if(!r.complete)r.cycle_ns=static_cast<int64_t>(now_ns()-st.t0);
   used=seq;const auto done=now_ns();const unsigned m=done<end?(done-start)/60000000000ull:15;
   // Record bucket by cycle start; master completion counts are tracked separately.
   completion[seq-1]=static_cast<uint8_t>(m);
   record(r,minute);if(r.complete&&r.valid&&r.sent){if(m<10)++minutes[m].finished;else ++tail;}
  }
  const auto elapsed=now_ns()-start;
  const bool duration_ok=elapsed>=uint64_t(seconds)*1000000000ull && used<capacity&&!interrupted;control_ok=duration_ok;
  set_packet_sequence(tx[0].data(),Stop|used);
  for(int i=0;i<20;++i){net.send_packet(tx[0].data(),lengths[0]);std::this_thread::sleep_for(std::chrono::milliseconds(2));}
  std::cout<<std::fixed<<std::setprecision(6)<<"MEASURED_SECONDS "<<elapsed/1e9<<" | TARGET "<<seconds<<" | "<<(duration_ok?"DURATION_OK":(interrupted?"INTERRUPTED":"CAP_REACHED_EARLY"))<<'\n';
  std::ofstream csv(c.output+".minutes.csv");if(!csv)throw std::runtime_error("cannot open minute CSV");
  csv<<"minute,attempts,valid_by_start,failed_by_start,master_sends,valid_completed_in_window,cycle_min_us,cycle_avg_us,cycle_max_us,late_valid\n";
  for(unsigned m=0;m<(seconds+59)/60;++m){const auto& b=minutes[m];const auto& z=b.metric[3];csv<<m+1<<','<<b.attempts<<','<<b.valid<<','<<b.failed<<','<<b.sent<<','<<b.finished<<',';if(z.n)csv<<z.lo/1000.0<<','<<z.sum/(1000.0*z.n)<<','<<z.hi/1000.0;else csv<<",,";csv<<','<<b.late<<'\n';}
  csv.flush();if(!csv)throw std::runtime_error("minute CSV write failed");
  std::cout<<"VALID_FINISHED_AFTER_WINDOW "<<tail<<'\n';
 }else{
  uint64_t last=now_ns();bool stopped=false;unsigned final_count=0;Row r;
  auto flush=[&](){if(st.seq&&logged<st.seq)record(r,0);};
  while(!interrupted&&now_ns()-last<(st.seq?2000000000ull:uint64_t(c.idle_ms)*1000000)){
   Packet p{};bool found=false;for(unsigned attempt=0;attempt<c.spin_batch;++attempt){if(receive(p)&&p.seq>=st.seq){found=true;break;}}
   if(!found)continue;
   if(p.seq&Stop){final_count=p.seq&~Stop;if(final_count>=st.seq&&final_count<=capacity){stopped=true;break;}continue;}
   if(p.seq>capacity)continue;
   const auto t=now_ns();if(p.seq>st.seq){flush();while(logged+1<p.seq)record(Row{},0);r=Row{};st.reset(p.seq,t);last=t;}
   if(st.done)continue;
   accept(p,r,t);
   if(!st.attempted&&((st.received&prior)==prior))send(r);
   if(st.sent&&(st.received|self)==all){finish(r);flush();}
  }
  flush();if(stopped)while(logged<final_count)record(Row{},0);
  control_ok=stopped;
  std::cout<<(stopped?"STOP RECEIVED":"STOP NOT RECEIVED")<<" | rows "<<logged<<'\n';
 }
 output.write(reinterpret_cast<const char*>(evidence.data()),logged);output.flush();if(!output)throw std::runtime_error("evidence write failed");
 if(c.id==1){std::ofstream finished(c.output+".completion.bin",std::ios::binary);finished.write(reinterpret_cast<const char*>(completion.data()),logged);finished.flush();if(!finished)throw std::runtime_error("completion evidence write failed");}
 std::ofstream histogram(c.output+".hist.csv");if(!histogram)throw std::runtime_error("cannot open histogram");
 histogram<<"lower_us,send,exchange,processing,cycle\n";for(unsigned i=0;i<HistBins;++i)histogram<<i<<','<<hist[0][i]<<','<<hist[1][i]<<','<<hist[2][i]<<','<<hist[3][i]<<'\n';
 histogram.flush();if(!histogram)throw std::runtime_error("histogram write failed");
 net.print_socket_stats();
 std::cout<<"CONTROL_DATAGRAMS "<<0<<'\n';
 std::cout<<"ORDER_ERRORS "<<order_errors<<" | WORK_DIGEST "<<work_digest<<"\n";
 std::cout<<"GOAL_120_LATE_VALID "<<total.goal_late<<" | DEADLINE_200_LATE_VALID "<<total.late<<"\n";
 if(c.id==1&&last3.n)std::cout<<"LAST_FROM_3_US "<<last3.lo/1000.0<<' '<<last3.sum/(1000.0*last3.n)<<' '<<last3.hi/1000.0<<"\n";
 auto stage=[](const char* name,const Stats& z){if(z.n)std::cout<<name<<' '<<z.lo/1000.0<<' '<<z.sum/(1000.0*z.n)<<' '<<z.hi/1000.0<<" | N "<<z.n<<'\n';};
 stage("FIRST_2_US",first2);stage("DELTA_2_TO_3_US",delta23);stage("WAIT_PRIOR_US",wait_prior);
 std::cout<<"INCOMPLETE_OR_INVALID "<<missed<<" | NOT_SENT "<<send_failed<<" | ON_TIME_LOCAL "<<total.valid-total.late<<" | LATE_LOCAL "<<total.late<<'\n';
 std::cout<<"DATA_DATAGRAMS "<<datagrams<<" | LOCAL_LATE_VALID "<<total.late<<'\n';
 std::cout<<"ATTEMPTS "<<total.attempts<<" | SENT "<<total.sent<<" | VALID "<<total.valid<<" | FAILED "<<total.failed<<"\nMetric MIN AVG MAX (us)\n";
 const char* names[]={"send","exchange","processing","cycle"};for(unsigned i=0;i<4;++i){const auto& z=total.metric[i];if(z.n)std::cout<<names[i]<<' '<<z.lo/1000.0<<' '<<z.sum/(1000.0*z.n)<<' '<<z.hi/1000.0<<'\n';}
 if(!control_ok)throw std::runtime_error("incomplete timed protocol; evidence saved");
}
}
int main(int argc,char** argv){try{auto c=cs::parse_args(argc,argv);cs::configure_runtime(c);cs::Network net(c);cs::timed_run(c,net);return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
