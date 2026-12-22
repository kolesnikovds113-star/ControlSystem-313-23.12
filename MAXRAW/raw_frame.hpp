#pragma once
#include <array>
#include <algorithm>
#include <cstddef>
#include <cstdint>
namespace cs::raw {
// Local experimental EtherType, distinct from the example's 0x88B5.
constexpr uint16_t EtherType=0x88B6;
constexpr unsigned LinkHeader=16, MinFrame=60, MaxBody=1486;
using Link=std::array<uint8_t,LinkHeader>;
inline Link header(const uint8_t* mac){Link h{};std::fill_n(h.begin(),6,255);std::copy_n(mac,6,h.begin()+6);h[12]=EtherType>>8;h[13]=EtherType&255;return h;}
inline void set_length(Link& h,unsigned n){h[14]=uint8_t(n>>8);h[15]=uint8_t(n);}
inline int length(const Link& h,unsigned frame,unsigned cap,const uint8_t* own=nullptr){
 if(frame<LinkHeader||(!std::all_of(h.begin(),h.begin()+6,[](uint8_t b){return b==255;})&&(!own||!std::equal(h.begin(),h.begin()+6,own)))||h[12]!=(EtherType>>8)||h[13]!=(EtherType&255))return 0;
 const unsigned n=(unsigned(h[14])<<8)|h[15];
 if(!n||n>MaxBody||n>cap||frame<LinkHeader+n||frame>std::max(MinFrame,LinkHeader+n))return 0;
 return int(n);
}
}
