#pragma once
#include "raw_frame.hpp"
#include <linux/if_packet.h>
#include <cstring>
namespace cs::raw {
// Kernel-provided TPACKET_V2 frame; validate all lengths before reading.
inline int read_ring_frame(const uint8_t* frame,unsigned stride,uint8_t* out,unsigned cap,const uint8_t* own,int ifindex,std::array<uint8_t,6>& source){
 constexpr unsigned addr_off=TPACKET_ALIGN(sizeof(tpacket2_hdr));
 if(stride<addr_off+sizeof(sockaddr_ll))return 0;
 tpacket2_hdr h{};sockaddr_ll addr{};
 std::memcpy(&h,frame,sizeof h);std::memcpy(&addr,frame+addr_off,sizeof addr);
 if(addr.sll_pkttype==PACKET_OUTGOING||addr.sll_ifindex!=ifindex||h.tp_snaplen!=h.tp_len||h.tp_mac<addr_off+sizeof addr||h.tp_mac>stride||h.tp_snaplen>stride-h.tp_mac||h.tp_snaplen<LinkHeader)return 0;
 Link link{};std::memcpy(link.data(),frame+h.tp_mac,link.size());
 if(std::equal(link.begin()+6,link.begin()+12,own))return 0;
 const int n=length(link,h.tp_snaplen,cap,own);
 if(n>0){std::memcpy(out,frame+h.tp_mac+LinkHeader,unsigned(n));std::copy_n(link.begin()+6,6,source.begin());}
 return n;
}
}
