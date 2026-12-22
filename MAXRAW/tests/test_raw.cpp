#include "raw_frame.hpp"
#include <cassert>
#include <iostream>
int main(){using namespace cs::raw;uint8_t mac[]={1,2,3,4,5,6};auto h=header(mac);unsigned ntest=0;
 for(unsigned n: {1u,24u,25u,43u,44u,45u,1024u,1424u,1486u}){set_length(h,n);const unsigned f=std::max(MinFrame,LinkHeader+n);assert(length(h,f,1486)==int(n));++ntest;assert(length(h,LinkHeader+n-1,1486)==0);++ntest;assert(length(h,f+1,1486)==0);++ntest;assert(length(h,f,n-1)==0);++ntest;auto bad=h;bad[12]^=1;assert(length(bad,f,1486)==0);++ntest;bad=h;bad[0]=0;assert(length(bad,f,1486)==0);++ntest;}
 set_length(h,0);assert(length(h,60,1486)==0);++ntest;set_length(h,1487);assert(length(h,1503,1600)==0);++ntest;auto uni=header(mac);set_length(uni,24);uint8_t dest[]={2,4,6,8,10,12};std::copy_n(dest,6,uni.begin());assert(length(uni,60,1486,dest)==24);++ntest;assert(length(uni,60,1486,mac)==0);++ntest;assert(length(uni,60,1486)==0);++ntest;std::cout<<ntest<<" RAW framing cases passed\n";}
