
#include "common.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>
namespace cs
{
void save_results(const Config& config, const std::vector<Row>& rows)
{
    std::ofstream out(config.output);
    if (!out)
    {
        throw std::runtime_error("cannot open " + config.output);
    }
    out << "run,seq,id,nodes,payload_bytes,received_mask,sent,complete,valid,send_ns,exchange_ns,"
           "processing_ns,cycle_ns,last_ns,miss\n";
    unsigned good = 0, miss = 0;
    for (unsigned i = 0; i < rows.size(); ++i)
    {
        const auto& row = rows[i];
        const bool success = row.complete && row.valid && row.sent;
        const bool late =
            config.id == 1 && (!success || row.cycle_ns > static_cast<int64_t>(DeadlineNs));
        good += success;
        miss += late;
        out << config.run << ',' << i + 1 << ',' << config.id << ',' << config.nodes << ','
            << config.size << ',' << row.received << ',' << row.sent << ',' << row.complete << ','
            << row.valid << ',' << row.send_ns << ',' << row.exchange_ns << ',' << row.processing_ns
            << ',' << row.cycle_ns << ',' << row.last_ns << ',';
        if (config.id == 1)
        {
            out << late;
        }
        else
        {
            out << -1;
        }
        out << '\n';
    }
    out.flush();
    if (!out)
    {
        throw std::runtime_error("CSV write failed");
    }
    std::cout << "Node " << config.id << ": complete+valid " << good << '/' << rows.size();
    if (config.id == 1)
    {
        std::cout << ", local deadline misses " << miss;
    }
    std::cout << ", CSV " << config.output << '\n';
}
}

