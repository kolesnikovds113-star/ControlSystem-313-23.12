#include "common.hpp"
#include <stdexcept>
#include <iostream>
#include <charconv>
#include <fstream>
#include <sstream>
#include <arpa/inet.h>
#ifdef CS_RAW
#include <net/if.h>
#endif
namespace cs {
void print_usage(){std::cout<<"controller --id N --nodes 3|4 --interface NAME_OR_IP [--iterations N] [--size 1000..50000] [--run N] [--group IP] [--port N] [--timeout-us N] [--idle-ms N] [--gap-us N] [--spin-batch 1..32] [--output FILE] [--local] [--cpu N] [--lock-memory] [--rt-priority 1..20]\n";std::cout<<"controller --config FILE | --check-config FILE\n";}
Config parse_args(int argc,char** argv){
 Config c;
 auto number=[](const std::string& s){unsigned n=0; auto r=std::from_chars(s.data(),s.data()+s.size(),n); if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size()) throw std::runtime_error("invalid number: "+s); return n;};
 for(int i=1;i<argc;++i){std::string k=argv[i];

  if(k=="--lock-memory"){c.lock_memory=true;continue;}
  if(k=="--local"){c.local=true;continue;}
  if(i+1==argc)throw std::runtime_error("missing value: "+k);
  std::string v=argv[++i];
  if(k=="--cpu"){const unsigned n=number(v);if(n>1023)throw std::runtime_error("invalid CPU");c.cpu=int(n);}
  else if(k=="--rt-priority"){c.rt_priority=number(v);if(!c.rt_priority||c.rt_priority>20)throw std::runtime_error("rt priority must be 1..20");}
  else if(k=="--id")c.id=number(v);else if(k=="--nodes")c.nodes=number(v);else if(k=="--iterations")c.iterations=number(v);else if(k=="--size")c.size=number(v);else if(k=="--port")c.port=number(v);else if(k=="--run")c.run=number(v);else if(k=="--timeout-us")c.timeout_us=number(v);else if(k=="--idle-ms")c.idle_ms=number(v);else if(k=="--gap-us")c.gap_us=number(v);else if(k=="--spin-batch")c.spin_batch=number(v);else if(k=="--interface")c.interface=v;else if(k=="--group")c.group=v;else if(k=="--output")c.output=v;else throw std::runtime_error("unknown option: "+k);
 }

#ifdef CS_RAW
 const bool bad_interface=c.local||c.interface.empty()||c.interface.size()>=IFNAMSIZ||c.interface.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.:-")!=std::string::npos;
#else
 in_addr a{},g{};
 const bool bad_interface=inet_pton(AF_INET,c.interface.c_str(),&a)!=1||inet_pton(AF_INET,c.group.c_str(),&g)!=1||!IN_MULTICAST(ntohl(g.s_addr));
#endif
 if((c.nodes!=3&&c.nodes!=4)||!c.id||c.id>c.nodes||!c.iterations||c.iterations>1000000||c.size<1000||c.size>MaxPayload||!c.port||c.port>65535||!c.run||c.timeout_us<200||c.timeout_us>1000000||c.idle_ms<100||c.idle_ms>600000||c.gap_us>1000000||!c.spin_batch||c.spin_batch>32||bad_interface)throw std::runtime_error("invalid configuration; see --help");
 if(c.output.empty())c.output="node"+std::to_string(c.id)+".csv";
 return c;
}
Config parse_config_text(const std::string& text){
 if(text.size()>65536||text.find('\0')!=std::string::npos)throw std::runtime_error("invalid config length or NUL");
 std::vector<std::string> tokens{"controller"};
 std::istringstream input(text);std::string line,token;
 while(std::getline(input,line)){
  const auto pos=line.find_first_not_of(" \t\r");if(pos==std::string::npos||line[pos]=='#')continue;
  std::istringstream words(line);while(words>>token){if(tokens.size()>=256)throw std::runtime_error("too many arguments");tokens.push_back(token);}
 }
 std::vector<char*> argv;argv.reserve(tokens.size());for(auto& t:tokens)argv.push_back(t.data());
 return parse_args(static_cast<int>(argv.size()),argv.data());
}
Config load_config(const std::string& path){
 std::ifstream in(path,std::ios::binary);if(!in)throw std::runtime_error("cannot open config: "+path);
 std::string text(65537,'\0');in.read(text.data(),static_cast<std::streamsize>(text.size()));
 if(in.bad()||in.gcount()>65536)throw std::runtime_error("cannot read config or config too large");
 text.resize(static_cast<std::size_t>(in.gcount()));return parse_config_text(text);
}
}
