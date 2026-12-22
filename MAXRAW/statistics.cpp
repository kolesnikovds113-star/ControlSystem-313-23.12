#include "common.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>
namespace cs {
void save_results(const Config& c,const std::vector<Row>& rows){
 std::ofstream out(c.output);if(!out)throw std::runtime_error("cannot open "+c.output);
 out<<"run,seq,id,nodes,payload_bytes,received_mask,sent,complete,valid,send_ns,exchange_ns,processing_ns,cycle_ns,last_ns,miss\n";
 unsigned good=0,miss=0;
 for(unsigned i=0;i<rows.size();++i){const auto& r=rows[i];const bool ok=r.complete&&r.valid&&r.sent;const bool late=c.id==1&&(!ok||r.cycle_ns>static_cast<int64_t>(DeadlineNs));good+=ok;miss+=late;
 out<<c.run<<','<<i+1<<','<<c.id<<','<<c.nodes<<','<<c.size<<','<<r.received<<','<<r.sent<<','<<r.complete<<','<<r.valid<<','<<r.send_ns<<','<<r.exchange_ns<<','<<r.processing_ns<<','<<r.cycle_ns<<','<<r.last_ns<<',';if(c.id==1)out<<late;else out<<-1;out<<'\n';}
 out.flush();if(!out)throw std::runtime_error("CSV write failed");std::cout<<"Node "<<c.id<<": complete+valid "<<good<<'/'<<rows.size();if(c.id==1)std::cout<<", local deadline misses "<<miss;std::cout<<", CSV "<<c.output<<'\n';
}
}
