#include "common.hpp"
#include "raw_frame.hpp"
#include <array>
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
static void exercise(const uint8_t* d, size_t n){
#ifdef FUZZ_CONFIG
 try { auto c=cs::parse_config_text(std::string(reinterpret_cast<const char*>(d),n));
 if(c.id<1||c.id>c.nodes||c.size<1000||c.size>cs::MaxPayload)std::abort(); }
 catch(const std::runtime_error&){}
#else
 if(n>=cs::raw::LinkHeader){cs::raw::Link h{};std::copy_n(d,h.size(),h.begin());
 int len=cs::raw::length(h,unsigned(n),cs::raw::MaxBody);if(len>0){
 if(size_t(len)+h.size()>n)std::abort();
 cs::Packet p{};
 if(cs::decode(d+h.size(),unsigned(len),p)&&(p.length+cs::Header!=unsigned(len)||p.part>=cs::parts(p.size)))std::abort();}}
 if(n>=4){cs::Config c;c.id=1+d[0]%3;c.nodes=3;c.run=1;c.size=1000+(unsigned(d[1])*256+d[2])%49001;
 unsigned part=d[3]%cs::parts(c.size);std::array<uint8_t,cs::MaxPayload> payload{};std::copy_n(d,std::min(n,payload.size()),payload.data());
 std::array<uint8_t,cs::Header+cs::Chunk> b{};auto len=cs::encode(b.data(),c,1,part,payload.data());cs::Packet p{};
 if(!cs::decode(b.data(),len,p)||p.part!=part||p.size!=c.size||!std::equal(p.data,p.data+p.length,payload.data()+part*cs::Chunk))std::abort();
 uint8_t mac[6]={2,0,0,0,0,1};auto h=cs::raw::header(mac);cs::raw::set_length(h,len);
 if(cs::raw::length(h,std::max(cs::raw::MinFrame,cs::raw::LinkHeader+len),cs::raw::MaxBody)!=int(len))std::abort();}
#endif
}
int main(){std::array<uint8_t,65537> b{};std::cin.read(reinterpret_cast<char*>(b.data()),b.size());exercise(b.data(),size_t(std::cin.gcount()));}
