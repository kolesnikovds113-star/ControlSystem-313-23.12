#include "common.hpp"
#include <cstring>
#include <thread>
#include <chrono>
#include <iostream>
namespace cs {
namespace {
using Payload=std::array<uint8_t,MaxPayload>;
struct State {
 unsigned seq=0,received=0; uint64_t t0=0; bool sent=false,attempted=false,done=false;
 std::array<uint64_t,MaxNodes> fragments{};
 std::array<Payload,MaxNodes> data{};
 void reset(unsigned s,uint64_t t){seq=s;t0=t;received=0;sent=attempted=done=false;fragments.fill(0);}
};
}
void run_controller(const Config& c,Network& net,std::vector<Row>& rows){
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
 auto send=[&](Row& r){st.attempted=true; const auto start=now_ns();bool ok=true;
  for(unsigned k=0;k<count;++k){set_packet_sequence(tx[k].data(),st.seq);if(!net.send_packet(tx[k].data(),lengths[k])){ok=false;break;}}
  r.send_ns=static_cast<int64_t>(now_ns()-start);r.sent=st.sent=ok;
 };
 auto accept=[&](const Packet& p,Row& r,uint64_t t){const unsigned idx=p.id-1,bit=1u<<idx;const uint64_t flag=1ull<<p.part;
  if(st.fragments[idx]&flag)return;
  std::memcpy(st.data[idx].data()+p.part*Chunk,p.data,p.length);st.fragments[idx]|=flag;
  if(st.fragments[idx]==full){st.received|=bit;r.received=st.received;if(p.id==c.nodes&&c.id==1)r.last_ns=static_cast<int64_t>(t-st.t0);}
 };
 auto finish=[&](Row& r){const auto t1=now_ns();r.exchange_ns=static_cast<int64_t>(t1-st.t0);bool ok=true;
  for(unsigned i=0;i<c.nodes;++i)if(i+1!=c.id)ok=(std::memcmp(st.data[i].data(),expected[i].data(),c.size)==0)&&ok;
  const auto t2=now_ns();r.processing_ns=static_cast<int64_t>(t2-t1);r.cycle_ns=static_cast<int64_t>(t2-st.t0);r.complete=true;r.valid=ok;st.done=true;
 };
 auto receive=[&](Packet& p){const int n=net.receive_packet(rx.data(),rx.size());return n>0&&decode(rx.data(),unsigned(n),p)&&p.kind==Data&&p.run==c.run&&p.nodes==c.nodes&&p.size==c.size&&p.id!=c.id&&p.seq<=c.iterations;};
 std::cout<<"READY node "<<c.id<<std::endl;
 if(c.id==1){
  for(unsigned seq=1;seq<=c.iterations;++seq){Row& r=rows[seq-1];st.reset(seq,now_ns());send(r);
   const auto deadline=st.t0+uint64_t(c.timeout_us)*1000;
   // Batch unsuccessful polls only; record actual receive and completion timestamps.
   while(st.sent&&!st.done&&now_ns()<deadline){
    for(unsigned attempt=0;attempt<c.spin_batch;++attempt){
     Packet p{};if(!receive(p)||p.seq!=seq)continue;
     const auto t=now_ns();if(t>=deadline)break;
     accept(p,r,t);if((st.received|self)==all){finish(r);break;}
    }
   }
   if(!r.complete)r.cycle_ns=static_cast<int64_t>(now_ns()-st.t0);
   if(c.gap_us)std::this_thread::sleep_for(std::chrono::microseconds(c.gap_us));
  }
 }else{
  uint64_t last=now_ns();
  while(now_ns()-last<uint64_t(c.idle_ms)*1000000){
   Packet p{};bool found=false;
   for(unsigned attempt=0;attempt<c.spin_batch;++attempt){if(receive(p)&&p.seq>=st.seq){found=true;break;}}
   if(!found)continue;
   const auto t=now_ns();if(p.seq>st.seq){/* An incomplete peer cycle has no observed finish; keep duration unknown. */st.reset(p.seq,t);last=t;}
   if(st.done)continue;
   Row& r=rows[st.seq-1];accept(p,r,t);
   if(!st.attempted&&(st.received&prior)==prior)send(r);
   if(st.sent&&(st.received|self)==all){finish(r);if(st.seq==c.iterations)break;}
  }
 }
}
}
