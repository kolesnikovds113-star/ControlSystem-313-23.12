#pragma once
#include "common.hpp"

namespace cs
{


constexpr unsigned StopFlag = 0x80000000u;
constexpr unsigned MaxFragments = (MaxPayload + Chunk - 1) / Chunk;
using Payload = std::array<uint8_t, MaxPayload>;


struct CycleState
{
    unsigned cycle_number = 0;
    unsigned received_mask = 0;
    uint64_t cycle_start = 0;
    bool sent = false;
    bool send_attempted = false;
    bool done = false;
    bool order_error = false;
    std::array<uint64_t, MaxNodes> fragment_masks{};
    std::array<Payload, MaxNodes> data{};

    void reset(unsigned new_cycle_number, uint64_t start_time);
};



class CycleExchange
{
    const Config& config;
    Network& network;
    const bool timed_mode;
    const unsigned work_rounds;
    const unsigned fragment_count;
    const unsigned self_mask;
    const unsigned all_nodes_mask;
    const unsigned prior_nodes_mask;
    const uint64_t full_fragment_mask;

    std::array<Payload, MaxNodes> expected_data{};
    std::array<uint8_t, Header + Chunk> receive_buffer{};
    std::array<std::array<uint8_t, Header + Chunk>, MaxFragments> send_buffers{};
    std::array<unsigned, MaxFragments> packet_lengths{};

public:
    CycleState state;
    uint64_t datagrams = 0;
    uint64_t order_errors = 0;
    uint64_t work_digest = 0;

    CycleExchange(const Config& config, Network& network, bool timed_mode, unsigned work_rounds = 0);

    bool receive_data_packet(Packet& packet);
    void send_data(Row& result);
    void accept_fragment(const Packet& packet, Row& result, uint64_t receive_time);
    bool received_prior_nodes() const;
    bool received_all_nodes() const;
    void finish_cycle(Row& result);
    void send_stop(unsigned final_cycle_number);
};

}
