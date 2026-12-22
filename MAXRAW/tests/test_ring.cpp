#include "raw_ring.hpp"
#include <cassert>
#include <iostream>
using namespace cs::raw;
int main(){
 std::array<uint8_t,2048> frame{};std::array<uint8_t,100> out{};std::array<uint8_t,6> src{1,2,3,4,5,6},own{6,5,4,3,2,1},got{};
 tpacket2_hdr h{};h.tp_mac=64;h.tp_len=h.tp_snaplen=60;
 sockaddr_ll a{};a.sll_ifindex=7;a.sll_pkttype=PACKET_BROADCAST;
 auto l=header(src.data());set_length(l,32);
 std::memcpy(frame.data()+TPACKET_ALIGN(sizeof h),&a,sizeof a);std::memcpy(frame.data()+64,l.data(),l.size());std::fill_n(frame.data()+64+l.size(),32,42);
 auto test=[&](){std::memcpy(frame.data(),&h,sizeof h);return read_ring_frame(frame.data(),frame.size(),out.data(),out.size(),own.data(),7,got);};
 assert(test()==32&&got==src&&out[31]==42);
 h.tp_snaplen=59;assert(test()==0);h.tp_snaplen=60;h.tp_mac=2040;assert(test()==0);h.tp_mac=64;
 h.tp_len=h.tp_snaplen=8;assert(test()==0);h.tp_len=h.tp_snaplen=60;
 a.sll_pkttype=PACKET_OUTGOING;std::memcpy(frame.data()+TPACKET_ALIGN(sizeof h),&a,sizeof a);assert(test()==0);
 a.sll_pkttype=PACKET_BROADCAST;a.sll_ifindex=9;std::memcpy(frame.data()+TPACKET_ALIGN(sizeof h),&a,sizeof a);assert(test()==0);
 std::cout<<"6 synthetic RX ring frame checks passed\n";
}
