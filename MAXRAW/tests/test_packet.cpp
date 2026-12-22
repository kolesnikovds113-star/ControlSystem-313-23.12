#include "common.hpp"
#include <cassert>
#include <iostream>
int main(){
 using namespace cs;
 std::array<uint8_t,MaxPayload> payload{};
 for(unsigned i=0;i<payload.size();++i)payload[i]=uint8_t(i*13+17);
 std::array<uint8_t,Header+Chunk> bytes{};
 for(unsigned size:{1000u,1400u,1401u,50000u}){
  Config c;c.id=2;c.nodes=4;c.run=123;c.size=size;
  for(unsigned k=0;k<parts(size);++k){
   auto n=encode(bytes.data(),c,19,k,payload.data());Packet p{};
   assert(decode(bytes.data(),n,p));assert(p.run==123&&p.seq==19&&p.id==2&&p.nodes==4&&p.size==size&&p.part==k);
   for(unsigned j=0;j<p.length;++j)assert(p.data[j]==payload[k*Chunk+j]);
   set_packet_sequence(bytes.data(),20);assert(decode(bytes.data(),n,p)&&p.seq==20&&p.part==k);
   assert(!decode(bytes.data(),n-1,p));assert(!decode(bytes.data(),Header-1,p));
   bytes[0]^=1;assert(!decode(bytes.data(),n,p));bytes[0]^=1;
   bytes[13]=0;assert(!decode(bytes.data(),n,p));
  }
 }
 Config c;c.id=1;c.nodes=3;c.run=123;c.size=1000;Packet p{};
 auto len=encode_control(bytes.data(),c,19,Start);assert(len==Header&&decode(bytes.data(),len,p)&&p.kind==Start&&p.length==0);
 assert(!decode(bytes.data(),len+1,p));assert(!decode(bytes.data(),len-1,p));
 encode_control(bytes.data(),c,19,Done);assert(!decode(bytes.data(),len,p));
 c.id=2;encode_control(bytes.data(),c,19,Done);assert(decode(bytes.data(),len,p)&&p.kind==Done&&p.id==2);
 encode_control(bytes.data(),c,19,Start);assert(!decode(bytes.data(),len,p));
 encode_control(bytes.data(),c,0x80000001u,Done);assert(!decode(bytes.data(),len,p));
 encode_control(bytes.data(),c,19,42);assert(!decode(bytes.data(),len,p));
 std::cout<<"Control frame tests passed\n";
 std::cout<<"Packet tests passed (1000/1400/1401/50000 bytes; malformed headers and truncated data)\n";
}
