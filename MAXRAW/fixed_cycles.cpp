
#include "exchange.hpp"
#include <thread>
#include <chrono>
#include <iostream>

namespace cs
{
namespace
{


void run_master(const Config& config, CycleExchange& exchange, std::vector<Row>& rows)
{
    auto& state = exchange.state;
    for (unsigned cycle_number = 1; cycle_number <= config.iterations; ++cycle_number)
    {
        Row& row = rows[cycle_number - 1];
        state.reset(cycle_number, now_ns());
        exchange.send_data(row);
        const auto deadline = state.cycle_start + uint64_t(config.timeout_us) * 1000;

        while (state.sent && !state.done && now_ns() < deadline)
        {
            for (unsigned attempt = 0; attempt < config.spin_batch; ++attempt)
            {
                Packet packet{};
                if (!exchange.receive_data_packet(packet) || packet.seq != cycle_number)
                {
                    continue;
                }
                const auto receive_time = now_ns();
                if (receive_time >= deadline)
                {
                    break;
                }
                exchange.accept_fragment(packet, row, receive_time);
                if (exchange.received_all_nodes())
                {
                    exchange.finish_cycle(row);
                    break;
                }
            }
        }
        if (!row.complete)
        {
            row.cycle_ns = static_cast<int64_t>(now_ns() - state.cycle_start);
        }
        if (config.gap_us)
        {
            std::this_thread::sleep_for(std::chrono::microseconds(config.gap_us));
        }
    }
}


void run_worker(const Config& config, CycleExchange& exchange, std::vector<Row>& rows)
{
    auto& state = exchange.state;
    uint64_t last_cycle_start = now_ns();
    while (now_ns() - last_cycle_start < uint64_t(config.idle_ms) * 1000000)
    {
        Packet packet{};
        bool found = false;
        for (unsigned attempt = 0; attempt < config.spin_batch; ++attempt)
        {
            if (exchange.receive_data_packet(packet) && packet.seq >= state.cycle_number)
            {
                found = true;
                break;
            }
        }
        if (!found)
        {
            continue;
        }
        const auto receive_time = now_ns();
        if (packet.seq > state.cycle_number)
        {
            state.reset(packet.seq, receive_time);
            last_cycle_start = receive_time;
        }
        if (state.done)
        {
            continue;
        }
        Row& row = rows[state.cycle_number - 1];
        exchange.accept_fragment(packet, row, receive_time);
        if (!state.send_attempted && exchange.received_prior_nodes())
        {
            exchange.send_data(row);
        }
        if (state.sent && exchange.received_all_nodes())
        {
            exchange.finish_cycle(row);
            if (state.cycle_number == config.iterations)
            {
                break;
            }
        }
    }
}

} // namespace

void run_controller(const Config& config, Network& network, std::vector<Row>& rows)
{
    CycleExchange exchange(config, network, false);
    std::cout << "READY node " << config.id << std::endl;
    if (config.id == 1)
    {
        run_master(config, exchange, rows);
    }
    else
    {
        run_worker(config, exchange, rows);
    }
}

}
