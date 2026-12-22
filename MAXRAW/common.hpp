#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <netinet/in.h>
#ifdef CS_RAW
#include <linux/if_packet.h>
#endif
namespace cs {
constexpr unsigned MaxNodes=4, MaxPayload=50000, Chunk=1400, Header=24;
constexpr uint64_t DeadlineNs=200000;
struct Config {
 unsigned id=0,nodes=0,iterations=10000,size=1000,port=5000,run=1,timeout_us=5000,idle_ms=10000,gap_us=0,spin_batch=1;
 std::string interface,group="239.0.0.1",output;
 bool local=false,lock_memory=false;
 int cpu=-1; unsigned rt_priority=0;
};
Config parse_args(int argc,char** argv);
Config parse_config_text(const std::string& text);
Config load_config(const std::string& path);
void print_usage();
uint64_t now_ns();
void configure_runtime(const Config& c);
void set_packet_sequence(uint8_t* out,unsigned seq);
struct Packet { unsigned run,seq,id,nodes,size,part; const uint8_t* data; unsigned length; unsigned kind=0; };
unsigned parts(unsigned size);
unsigned encode(uint8_t* out,const Config& c,unsigned seq,unsigned part,const uint8_t* data);
constexpr unsigned Data=0, Start=1, Done=2;
unsigned encode_control(uint8_t* out,const Config& c,unsigned seq,unsigned kind);
bool decode(const uint8_t* buf,unsigned len,Packet& p);
class Network {
 int fd_=-1;
 uint64_t tx_errors_=0; int last_tx_errno_=0;
#ifdef CS_RAW
 sockaddr_ll dst_{}; std::array<uint8_t,16> tx_header_{}; std::array<uint8_t,6> last_src_{},master_mac_{}; bool master_known_=false;
 void* rx_ring_=nullptr; size_t rx_ring_bytes_=0; unsigned rx_ring_frames_=0,rx_ring_index_=0,rx_ring_stride_=0;
 int receive_ring(uint8_t* data,unsigned cap);
 bool send_impl(const uint8_t* data,unsigned len,bool to_master);
#else
 sockaddr_in dst_{};
#endif
 public:
 explicit Network(const Config& c); ~Network();
 Network(const Network&)=delete; Network& operator=(const Network&)=delete;
 bool send_packet(const uint8_t* data,unsigned len);
 void remember_master();
 bool send_to_master(const uint8_t* data,unsigned len);
 int receive_packet(uint8_t* data,unsigned cap);
 void print_socket_stats() const;
};
struct Row {
 int64_t send_ns=-1,exchange_ns=-1,processing_ns=-1,cycle_ns=-1,last_ns=-1,peer2_ns=-1,prior_ns=-1;
 unsigned received=0; bool sent=false,valid=false,complete=false;
};
void run_controller(const Config& c, Network& net, std::vector<Row>& rows);
void save_results(const Config& c,const std::vector<Row>& rows);
}
