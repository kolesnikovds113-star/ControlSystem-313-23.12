
#include "timed.hpp"
#include "exchange.hpp"
#include "timed_results.hpp"
#include <cstring>
#include <iostream>
#include <cstdlib>
#include <stdexcept>
#include <iomanip>
#include <charconv>
#include <csignal>

namespace cs
{
namespace
{

volatile std::sig_atomic_t interrupted = 0;

void on_signal(int)
{
    interrupted = 1;
}


unsigned read_env_number(const char* key, unsigned default_value, unsigned maximum)
{
    const char* text = std::getenv(key);
    if (!text)
    {
        return default_value;
    }
    unsigned number = 0;
    const char* end = text + std::strlen(text);
    auto conversion = std::from_chars(text, end, number);
    if (conversion.ec != std::errc{} || conversion.ptr != end ||
        !number || number > maximum)
        {
        throw std::runtime_error(std::string("invalid ") + key);
    }
    return number;
}

bool run_master(const Config& config, CycleExchange& exchange, TimedResults& results,
                unsigned seconds, unsigned capacity, unsigned progress)
                {
    auto& state = exchange.state;
    const uint64_t start = now_ns(), end = start + uint64_t(seconds) * 1000000000ull;
    unsigned used = 0, reported = 0;
    for (unsigned cycle_number = 1; cycle_number <= capacity; ++cycle_number)
    {
        const auto before = now_ns();
        if (before >= end || interrupted)
        {
            break;
        }
        const unsigned tick = (before - start) / (uint64_t(progress) * 1000000000ull);
        if (tick > reported)
        {
            std::cout << "ELAPSED " << tick * progress << " s | attempts " << results.total.attempts
                      << " | valid " << results.total.valid << " | failed " << results.total.failed
                      << std::endl;
            reported = tick;
        }
        const auto cycle_start = now_ns();
        if (cycle_start >= end)
        {
            break;
        }
        const unsigned minute = (cycle_start - start) / 60000000000ull;
        Row row;
        state.reset(cycle_number, cycle_start);
        exchange.send_data(row);
        const auto deadline = state.cycle_start + uint64_t(config.timeout_us) * 1000;
        while (state.sent && !state.done && !interrupted && now_ns() < deadline)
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
        used = cycle_number;
        const auto done = now_ns();
        const unsigned minute_index = done < end ? (done - start) / 60000000000ull : AfterWindow;

        results.record_completion(cycle_number, minute_index);
        results.record_cycle(row, minute);
        results.count_completion(minute_index, row);
    }
    const auto elapsed = now_ns() - start;
    const bool duration_ok =
        elapsed >= uint64_t(seconds) * 1000000000ull && used < capacity && !interrupted;
    exchange.send_stop(used);
    std::cout << std::fixed << std::setprecision(6) << "MEASURED_SECONDS " << elapsed / 1e9
              << " | TARGET " << seconds << " | "
              << (duration_ok ? "DURATION_OK"
                              : (interrupted ? "INTERRUPTED" : "CAP_REACHED_EARLY"))
              << '\n';
    results.save_minutes(seconds);
    return duration_ok;
}


void record_current_cycle(const CycleState& state, TimedResults& results, const Row& row)
{
    if (state.cycle_number && results.logged < state.cycle_number)
    {
        results.record_cycle(row, 0);
    }
}

bool run_worker(const Config& config, CycleExchange& exchange, TimedResults& results,
                unsigned capacity)
                {
    auto& state = exchange.state;
    uint64_t last_cycle_start = now_ns();
    bool stopped = false;
    unsigned final_count = 0;
    Row row;
    while (!interrupted &&
           now_ns() - last_cycle_start < (state.cycle_number ? 2000000000ull : uint64_t(config.idle_ms) * 1000000))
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
        if (packet.seq & StopFlag)
        {
            final_count = packet.seq & ~StopFlag;
            if (final_count >= state.cycle_number && final_count <= capacity)
            {
                stopped = true;
                break;
            }
            continue;
        }
        if (packet.seq > capacity)
        {
            continue;
        }
        const auto receive_time = now_ns();
        if (packet.seq > state.cycle_number)
        {
            record_current_cycle(state, results, row);
            while (results.logged + 1 < packet.seq)
            {
                results.record_cycle(Row{}, 0);
            }
            row = Row{};
            state.reset(packet.seq, receive_time);
            last_cycle_start = receive_time;
        }
        if (state.done)
        {
            continue;
        }
        exchange.accept_fragment(packet, row, receive_time);
        if (!state.send_attempted && exchange.received_prior_nodes())
        {
            exchange.send_data(row);
        }
        if (state.sent && exchange.received_all_nodes())
        {
            exchange.finish_cycle(row);
            record_current_cycle(state, results, row);
        }
    }
    record_current_cycle(state, results, row);
    if (stopped)
    {
        while (results.logged < final_count)
        {
            results.record_cycle(Row{}, 0);
        }
    }
    std::cout << (stopped ? "STOP RECEIVED" : "STOP NOT RECEIVED") << " | rows " << results.logged
              << '\n';
    return stopped;
}

} // namespace

void timed_run(const Config& config, Network& network)
{
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);
    std::signal(SIGHUP, on_signal);
    const unsigned seconds = read_env_number("CS_SECONDS", 600, 600);
    const std::string mode = std::getenv("CS_ORDER") ? std::getenv("CS_ORDER") : "sequential";
    if (mode != "sequential")
    {
        throw std::runtime_error("STRICT permits only sequential 1->2->3");
    }
    if (config.nodes != 3)
    {
        throw std::runtime_error("STRICT requires exactly three nodes");
    }

    const unsigned capacity =
        read_env_number("CS_EVIDENCE_MIB", config.local ? 128 : 32, 256) * 1024u * 1024u;
    if (config.lock_memory || config.rt_priority || config.gap_us)
    {
        throw std::runtime_error("timed mode requires no mlockall, RT or artificial gaps");
    }
    const unsigned progress = read_env_number("CS_PROGRESS_SECONDS", 5, 600);
    const unsigned work_rounds = read_env_number("CS_WORK_ROUNDS", 1, 1000);

    TimedResults results(config, capacity);
    CycleExchange exchange(config, network, true, work_rounds);
    std::cout << "META run=" << config.run << " nodes=" << config.nodes << " id=" << config.id
              << " seconds=" << seconds << " size=" << config.size << " local=" << config.local
              << " capacity=" << capacity << " order=" << mode << "\nWORK_ROUNDS " << work_rounds
              << "\nREADY node " << config.id << std::endl;

    bool control_ok;
    if (config.id == 1)
    {
        control_ok = run_master(config, exchange, results, seconds, capacity, progress);
    }
    else
    {
        control_ok = run_worker(config, exchange, results, capacity);
    }

    
    results.save_evidence();
    network.print_socket_stats();
    results.print_summary(exchange.datagrams, exchange.order_errors, exchange.work_digest);
    if (!control_ok)
    {
        throw std::runtime_error("incomplete timed protocol; evidence saved");
    }
}

}
