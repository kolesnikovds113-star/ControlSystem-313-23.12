#include "common.hpp"
#include "raw_frame.hpp"
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <system_error>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <sys/uio.h>
#include <sys/mman.h>
#include <iostream>
#include "raw_ring.hpp"
#include <net/if.h>
#include <net/if_arp.h>
#include <arpa/inet.h>
#include <time.h>
namespace cs {
uint64_t now_ns(){timespec t{};clock_gettime(CLOCK_MONOTONIC_RAW,&t);return uint64_t(t.tv_sec)*1000000000ull+t.tv_nsec;}
static void check(int r,const char* s){if(r<0)throw std::system_error(errno,std::generic_category(),s);}
Network::Network(const Config& c){
 if(c.interface.empty()||c.interface.size()>=IFNAMSIZ)throw std::runtime_error("invalid interface name");
 if(c.local)throw std::runtime_error("RAW requires a physical Ethernet segment; no UDP fallback");
 const unsigned idx=if_nametoindex(c.interface.c_str());if(!idx)throw std::runtime_error("unknown interface: "+c.interface);
 fd_=socket(AF_PACKET,SOCK_RAW|SOCK_NONBLOCK|SOCK_CLOEXEC,htons(raw::EtherType));check(fd_,"AF_PACKET socket (requires CAP_NET_RAW)");
 try{
 ifreq req{};std::memcpy(req.ifr_name,c.interface.c_str(),c.interface.size()+1);
 check(ioctl(fd_,SIOCGIFHWADDR,&req),"SIOCGIFHWADDR");if(req.ifr_hwaddr.sa_family!=ARPHRD_ETHER)throw std::runtime_error("not an Ethernet interface");
 tx_header_=raw::header(reinterpret_cast<const uint8_t*>(req.ifr_hwaddr.sa_data));
 check(ioctl(fd_,SIOCGIFFLAGS,&req),"SIOCGIFFLAGS");if(!(req.ifr_flags&IFF_UP)||!(req.ifr_flags&IFF_BROADCAST))throw std::runtime_error("interface is not UP/broadcast capable");
 check(ioctl(fd_,SIOCGIFMTU,&req),"SIOCGIFMTU");if(req.ifr_mtu<int(Header+Chunk+2))throw std::runtime_error("MTU too small for configured fragment format");
 int buf=4*1024*1024;check(setsockopt(fd_,SOL_SOCKET,SO_RCVBUF,&buf,sizeof buf),"SO_RCVBUF");check(setsockopt(fd_,SOL_SOCKET,SO_SNDBUF,&buf,sizeof buf),"SO_SNDBUF");
 sockaddr_ll bindto{};bindto.sll_family=AF_PACKET;bindto.sll_protocol=htons(raw::EtherType);bindto.sll_ifindex=int(idx);check(bind(fd_,reinterpret_cast<sockaddr*>(&bindto),sizeof bindto),"AF_PACKET bind");
 dst_=bindto;dst_.sll_halen=6;std::memset(dst_.sll_addr,255,6);
 // Opt-in bypass: can drop on busy TX queues, never hide failed sends.
 int one=1;
#ifdef PACKET_IGNORE_OUTGOING
 check(setsockopt(fd_,SOL_PACKET,PACKET_IGNORE_OUTGOING,&one,sizeof one),"PACKET_IGNORE_OUTGOING");
#endif
 const char* bypass=std::getenv("CS_QDISC_BYPASS");
 if(bypass&&std::strcmp(bypass,"0")&&std::strcmp(bypass,"1"))throw std::runtime_error("invalid CS_QDISC_BYPASS");
 if(bypass&&std::strcmp(bypass,"1")==0)check(setsockopt(fd_,SOL_PACKET,PACKET_QDISC_BYPASS,&one,sizeof one),"PACKET_QDISC_BYPASS");
 // Optional low-latency TPACKET_V2 RX ring. V2 exposes individual frames,
 // unlike V3 block retirement. Stable recvmsg remains the default.
 const char* ring=std::getenv("CS_RX_RING");
 if(ring&&std::strcmp(ring,"0")&&std::strcmp(ring,"1"))throw std::runtime_error("invalid CS_RX_RING");
 if(ring&&std::strcmp(ring,"1")==0){
  int version=TPACKET_V2;check(setsockopt(fd_,SOL_PACKET,PACKET_VERSION,&version,sizeof version),"PACKET_VERSION V2");
  const long page=sysconf(_SC_PAGESIZE);if(page<=0||page%2048)throw std::runtime_error("unsupported page size for RX ring");
  tpacket_req req{};req.tp_block_size=unsigned(page);req.tp_block_nr=64;req.tp_frame_size=2048;req.tp_frame_nr=req.tp_block_nr*(req.tp_block_size/req.tp_frame_size);
  check(setsockopt(fd_,SOL_PACKET,PACKET_RX_RING,&req,sizeof req),"PACKET_RX_RING");
  rx_ring_bytes_=size_t(req.tp_block_size)*req.tp_block_nr;
  auto* mapping=mmap(nullptr,rx_ring_bytes_,PROT_READ|PROT_WRITE,MAP_SHARED,fd_,0);
  if(mapping==MAP_FAILED)throw std::system_error(errno,std::generic_category(),"RX ring mmap");
  rx_ring_=mapping;rx_ring_frames_=req.tp_frame_nr;rx_ring_stride_=req.tp_frame_size;
 }
 std::cout<<"RX_PATH "<<(rx_ring_?"TPACKET_V2":"RECVMSG")<<'\n';
 }catch(...){if(rx_ring_)munmap(rx_ring_,rx_ring_bytes_);close(fd_);fd_=-1;throw;}
}
Network::~Network(){if(rx_ring_)munmap(rx_ring_,rx_ring_bytes_);if(fd_>=0)close(fd_);}
bool Network::send_packet(const uint8_t* data,unsigned len){return send_impl(data,len,false);}
void Network::remember_master(){master_mac_=last_src_;master_known_=true;}
bool Network::send_to_master(const uint8_t* data,unsigned len){return master_known_&&send_impl(data,len,true);}
bool Network::send_impl(const uint8_t* data,unsigned len,bool to_master){
 if(!len||len>raw::MaxBody)return false;
 auto h=tx_header_;auto dst=dst_;
 if(to_master){std::copy(master_mac_.begin(),master_mac_.end(),h.begin());std::copy(master_mac_.begin(),master_mac_.end(),dst.sll_addr);}
 raw::set_length(h,len);const std::array<uint8_t,raw::MinFrame> zeros{};
 const unsigned pad=raw::LinkHeader+len<raw::MinFrame?raw::MinFrame-raw::LinkHeader-len:0;
 iovec vec[3]={{h.data(),h.size()},{const_cast<uint8_t*>(data),len},{const_cast<uint8_t*>(zeros.data()),pad}};
 msghdr msg{};msg.msg_name=&dst;msg.msg_namelen=sizeof dst;msg.msg_iov=vec;msg.msg_iovlen=pad?3:2;
 ssize_t n;do{n=sendmsg(fd_,&msg,0);}while(n<0&&errno==EINTR);if(n!=ssize_t(raw::LinkHeader+len+pad)){++tx_errors_;last_tx_errno_=n<0?errno:0;return false;}return true;
}
void Network::print_socket_stats() const{
 tpacket_stats stats{};socklen_t n=sizeof stats;
 if(getsockopt(fd_,SOL_PACKET,PACKET_STATISTICS,&stats,&n)==0)
  std::cout<<"SOCKET_RX_PACKETS "<<stats.tp_packets<<" | SOCKET_RX_DROPS "<<stats.tp_drops<<'\n';
 else std::cout<<"SOCKET_STATS_UNAVAILABLE "<<errno<<'\n';
 std::cout<<"TX_SYSCALL_ERRORS "<<tx_errors_<<" | LAST_TX_ERRNO "<<last_tx_errno_<<'\n';
}
int Network::receive_ring(uint8_t* data,unsigned cap){
 auto* frame=static_cast<uint8_t*>(rx_ring_)+size_t(rx_ring_index_)*rx_ring_stride_;
 auto* h=reinterpret_cast<tpacket2_hdr*>(frame);
 if(!(__atomic_load_n(&h->tp_status,__ATOMIC_ACQUIRE)&TP_STATUS_USER))return -1;
 const int n=raw::read_ring_frame(frame,rx_ring_stride_,data,cap,tx_header_.data()+6,dst_.sll_ifindex,last_src_);
 __atomic_store_n(&h->tp_status,TP_STATUS_KERNEL,__ATOMIC_RELEASE);
 if(++rx_ring_index_==rx_ring_frames_)rx_ring_index_=0;
 return n;
}
int Network::receive_packet(uint8_t* data,unsigned cap){
 if(rx_ring_)return receive_ring(data,cap);
 raw::Link h{};sockaddr_ll src{};std::array<uint8_t,raw::MinFrame> pad{};
 iovec vec[3]={{h.data(),h.size()},{data,cap},{pad.data(),pad.size()}};msghdr msg{};msg.msg_name=&src;msg.msg_namelen=sizeof src;msg.msg_iov=vec;msg.msg_iovlen=3;
 const ssize_t n=recvmsg(fd_,&msg,MSG_TRUNC);if(n<0){if(errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR)return -1;throw std::system_error(errno,std::generic_category(),"RAW recvmsg");}
 if(src.sll_pkttype==PACKET_OUTGOING||src.sll_ifindex!=dst_.sll_ifindex||n<ssize_t(raw::LinkHeader)||std::equal(h.begin()+6,h.begin()+12,tx_header_.begin()+6))return 0;
 const int len=raw::length(h,unsigned(n),cap,tx_header_.data()+6);
 if(len>0)std::copy_n(h.begin()+6,6,last_src_.begin());
 return len;
}
}
