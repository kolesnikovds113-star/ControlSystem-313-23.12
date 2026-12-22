#include "common.hpp"
#include <iostream>
int main(int argc,char** argv){try{if(argc!=2){std::cerr<<"Usage: sudo ./raw_probe INTERFACE\n";return 2;}cs::Config c;c.interface=argv[1];cs::Network n(c);std::cout<<"RAW SOCKET OK (AF_PACKET, EtherType 0x88B6); link exchange not tested\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
