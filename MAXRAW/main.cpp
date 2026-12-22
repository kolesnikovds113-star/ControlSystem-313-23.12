#include "common.hpp"
#include <iostream>
#include <exception>
#include <sys/resource.h>
#ifdef CS_DEBUG_CRASH
void crash_test();
#endif
int main(int argc,char** argv){try{
 if(argc==2&&std::string(argv[1])=="--help"){cs::print_usage();return 0;}
#ifdef CS_DEBUG_CRASH
 if(argc==2&&std::string(argv[1])=="--crash-test"){crash_test();return 1;}
#endif
 if(argc==3&&std::string(argv[1])=="--check-config"){auto c=cs::load_config(argv[2]);std::cout<<"CONFIG OK: node "<<c.id<<"/"<<c.nodes<<", "<<c.size<<" bytes, "<<c.iterations<<" iterations\n";return 0;}
 auto c=(argc==3&&std::string(argv[1])=="--config")?cs::load_config(argv[2]):cs::parse_args(argc,argv);cs::configure_runtime(c);std::vector<cs::Row> rows(c.iterations);cs::Network net(c);
 rusage before{},after{};getrusage(RUSAGE_SELF,&before);cs::run_controller(c,net,rows);getrusage(RUSAGE_SELF,&after);
 cs::save_results(c,rows);std::cout<<"Runtime: voluntary switches "<<after.ru_nvcsw-before.ru_nvcsw<<", involuntary switches "<<after.ru_nivcsw-before.ru_nivcsw<<", minor faults "<<after.ru_minflt-before.ru_minflt<<", major faults "<<after.ru_majflt-before.ru_majflt<<'\n';return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
