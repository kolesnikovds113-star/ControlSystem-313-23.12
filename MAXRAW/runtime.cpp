#include "common.hpp"
#include <sched.h>
#include <sys/mman.h>
#include <system_error>
#include <stdexcept>
#include <cerrno>
namespace cs {
void configure_runtime(const Config& c){
 if(c.rt_priority && c.cpu<0)throw std::runtime_error("RT requires a dedicated --cpu");
 if(c.cpu>=0){cpu_set_t set;CPU_ZERO(&set);CPU_SET(c.cpu,&set);if(sched_setaffinity(0,sizeof set,&set)<0)throw std::system_error(errno,std::generic_category(),"sched_setaffinity");}
 if(c.lock_memory && mlockall(MCL_CURRENT|MCL_FUTURE)<0)throw std::system_error(errno,std::generic_category(),"mlockall");
 if(c.rt_priority){sched_param p{};p.sched_priority=int(c.rt_priority);if(sched_setscheduler(0,SCHED_FIFO,&p)<0)throw std::system_error(errno,std::generic_category(),"sched_setscheduler");}
}
}
