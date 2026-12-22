

#include "common.hpp"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace cs
{
namespace
{
constexpr unsigned StopBit = 0x80000000u;
Config settings;
uint64_t clock_ns = 0;
unsigned next_cycle = 1;
bool timed_test = false;
bool mixed = false;
bool stop_generated = false;
std::deque<std::vector<uint8_t>> incoming;

std::vector<uint8_t> make_data(unsigned sender, unsigned cycle_number, unsigned part,
                              bool corrupt = false)
                              {
    Config peer = settings;
    peer.id = sender;
    std::array<uint8_t, MaxPayload> payload{};
    for (unsigned index = 0; index < peer.size; ++index)
    {
        payload[index] = uint8_t(((sender - 1) * 71 + index * 13 + 17) & 255);
    }
    if (corrupt)
    {
        payload[0] ^= 1;
    }
    std::vector<uint8_t> bytes(Header + Chunk);
    bytes.resize(encode(bytes.data(), peer, cycle_number, part, payload.data()));
    return bytes;
}

void queue_peer(unsigned sender, unsigned cycle_number, bool duplicate = false,
                bool corrupt = false)
                {
    for (unsigned part = 0; part < parts(settings.size); ++part)
    {
        auto bytes = make_data(sender, cycle_number, part, corrupt);
        incoming.push_back(bytes);
        if (duplicate)
        {
            incoming.push_back(bytes);
        }
    }
}

void queue_cycle(unsigned cycle_number)
{
    
    unsigned scenario = mixed ? cycle_number % 7 : 0;
    for (unsigned index = 1; index <= settings.nodes; ++index)
    {
        const unsigned sender = scenario == 5 ? settings.nodes + 1 - index : index;
        if (sender == settings.id || (scenario == 4 && sender == settings.nodes))
        {
            continue;
        }
        queue_peer(sender, cycle_number, scenario == 2, scenario == 3 && sender == 1 + (settings.id == 1));
    }
}
}



uint64_t now_ns()
{
    clock_ns += 10000;
    return clock_ns;
}

Network::Network(const Config& config)
{
    settings = config;
    mixed = std::getenv("SCRIPT_MIXED") != nullptr;
    timed_test = std::getenv("SCRIPT_TIMED") != nullptr;
    std::cout << "SCRIPTED_SIMULATION (synthetic time, not Ethernet)\n";
}

Network::~Network() = default;

bool Network::send_packet(const uint8_t* bytes, unsigned length)
{
    Packet packet{};
    if (!decode(bytes, length, packet))
    {
        throw std::runtime_error("invalid outgoing test packet");
    }
    if (packet.seq & StopBit)
    {
        return true;
    }
    if (mixed && packet.seq % 7 == 6)
    {
        return false;
    }
    if (settings.id == 1 && packet.part + 1 == parts(packet.size))
    {
        queue_cycle(packet.seq);
    }
    return true;
}

int Network::receive_packet(uint8_t* data, unsigned capacity)
{
    if (incoming.empty() && settings.id != 1)
    {
        const unsigned final_cycle = timed_test ? 14 : settings.iterations;
        if (next_cycle <= final_cycle)
        {
            
            if (mixed && next_cycle == 4)
            {
                ++next_cycle;
            }
            if (next_cycle <= final_cycle)
            {
                queue_cycle(next_cycle++);
            }
        }
        else if (timed_test && !stop_generated)
        {
            incoming.push_back(make_data(1, StopBit | final_cycle, 0));
            stop_generated = true;
        }
    }
    if (incoming.empty())
    {
        return -1;
    }
    const auto& bytes = incoming.front();
    if (bytes.size() > capacity)
    {
        incoming.pop_front();
        return 0;
    }
    const int size = int(bytes.size());
    std::memcpy(data, bytes.data(), bytes.size());
    incoming.pop_front();
    return size;
}

void Network::print_socket_stats() const {}
void Network::remember_master()
{
}
bool Network::send_to_master(const uint8_t*, unsigned)
{
    return false;
}
}
