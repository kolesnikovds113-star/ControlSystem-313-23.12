#include "common.hpp"
#include <cstring>
#include <algorithm>
#include <arpa/inet.h>
namespace cs {
static constexpr uint32_t Magic=0x43535931;
static void put32(uint8_t* p,uint32_t v){v=htonl(v);std::memcpy(p,&v,4);}
static uint32_t get32(const uint8_t* p){uint32_t v;std::memcpy(&v,p,4);return ntohl(v);}
void set_packet_sequence(uint8_t* out,unsigned seq){put32(out+8,seq);}
unsigned parts(unsigned size){return (size+Chunk-1)/Chunk;}
unsigned encode(uint8_t* out,const Config& c,unsigned seq,unsigned part,const uint8_t* data){
 const unsigned offset=part*Chunk,len=std::min(Chunk,c.size-offset);
 put32(out,Magic);put32(out+4,c.run);put32(out+8,seq);put32(out+12,(c.id<<16)|c.nodes);put32(out+16,c.size);put32(out+20,(1u<<16)|part);
 std::memcpy(out+Header,data+offset,len);return Header+len;
}
unsigned encode_control(uint8_t* out,const Config& c,unsigned seq,unsigned kind){
 put32(out,Magic);put32(out+4,c.run);put32(out+8,seq);put32(out+12,(c.id<<16)|c.nodes);put32(out+16,c.size);put32(out+20,(2u<<16)|kind);return Header;
}
bool decode(const uint8_t* b,unsigned len,Packet& p){
 if(len<Header||get32(b)!=Magic)return false;
 const auto ids=get32(b+12), vp=get32(b+20);
 p={get32(b+4),get32(b+8),ids>>16,ids&65535,get32(b+16),vp&65535,b+Header,len-Header};
 if(!p.run||!p.seq||(p.nodes!=3&&p.nodes!=4)||!p.id||p.id>p.nodes||p.size<1000||p.size>MaxPayload)return false;
 if((vp>>16)==2){p.kind=p.part;p.part=0;return p.seq<0x80000000u&&p.length==0&&((p.kind==Start&&p.id==1)||(p.kind==Done&&p.id!=1));}
 if((vp>>16)!=1||p.part>=parts(p.size))return false;
 return p.length==std::min(Chunk,p.size-p.part*Chunk);
}
}
