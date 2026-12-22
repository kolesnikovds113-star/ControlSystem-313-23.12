
#include "exchange.hpp"
#include <cstring>
#include <thread>
#include <chrono>

namespace cs
{

void CycleState::reset(unsigned new_cycle_number, uint64_t start_time)
{
    cycle_number = new_cycle_number;
    cycle_start = start_time;
    received_mask = 0;
    sent = send_attempted = done = order_error = false;
    fragment_masks.fill(0);
}

CycleExchange::CycleExchange(const Config& settings, Network& connection, bool is_timed,
                             unsigned rounds)
    : config(settings),
      network(connection),
      timed_mode(is_timed),
      work_rounds(rounds),
      fragment_count(parts(config.size)),
      self_mask(1u << (config.id - 1)),
      all_nodes_mask((1u << config.nodes) - 1),
      prior_nodes_mask(self_mask - 1),
      full_fragment_mask((1ull << fragment_count) - 1)
      {
    
    
    for (unsigned node_index = 0; node_index < config.nodes; ++node_index)
    {
        for (unsigned byte_index = 0; byte_index < config.size; ++byte_index)
        {
            expected_data[node_index][byte_index] =
                uint8_t((node_index * 71 + byte_index * 13 + 17) & 255);
        }
    }

    
    for (unsigned fragment = 0; fragment < fragment_count; ++fragment)
    {
        packet_lengths[fragment] = encode(send_buffers[fragment].data(), config, 0,
                                         fragment, expected_data[config.id - 1].data());
    }
}

bool CycleExchange::receive_data_packet(Packet& packet)
{
    const int received_bytes = network.receive_packet(receive_buffer.data(), receive_buffer.size());
    if (received_bytes <= 0 ||
        !decode(receive_buffer.data(), unsigned(received_bytes), packet))
        {
        return false;
    }

    
    if (packet.kind != Data || packet.run != config.run || packet.nodes != config.nodes ||
        packet.size != config.size || packet.id == config.id)
        {
        return false;
    }
    if (!timed_mode)
    {
        return packet.seq <= config.iterations;
    }
    
    return packet.seq < StopFlag ||
           (config.id != 1 && packet.id == 1 && (packet.seq & StopFlag));
}

void CycleExchange::send_data(Row& result)
{
    state.send_attempted = true;
    const auto send_start = now_ns();
    if (timed_mode && config.id != 1)
    {
        result.prior_ns = static_cast<int64_t>(send_start - state.cycle_start);
    }

    bool success = true;
    for (unsigned fragment = 0; fragment < fragment_count; ++fragment)
    {
        
        set_packet_sequence(send_buffers[fragment].data(), state.cycle_number);
        if (!network.send_packet(send_buffers[fragment].data(), packet_lengths[fragment]))
        {
            success = false;
            break;
        }
        if (timed_mode)
        {
            ++datagrams;
        }
    }
    result.send_ns = static_cast<int64_t>(now_ns() - send_start);
    result.sent = state.sent = success;
}

void CycleExchange::accept_fragment(const Packet& packet, Row& result, uint64_t receive_time)
{
    const unsigned sender_index = packet.id - 1;
    const unsigned sender_bit = 1u << sender_index;
    const uint64_t fragment_bit = 1ull << packet.part;

    
    if (state.fragment_masks[sender_index] & fragment_bit)
    {
        return;
    }
    std::memcpy(state.data[sender_index].data() + packet.part * Chunk,
                packet.data, packet.length);
    state.fragment_masks[sender_index] |= fragment_bit;

    
    if (state.fragment_masks[sender_index] == full_fragment_mask)
    {
        if (timed_mode)
        {
            if (config.id == 1 && packet.id == 2)
            {
                result.peer2_ns = static_cast<int64_t>(receive_time - state.cycle_start);
            }
            if (config.id == 1 && packet.id == 3)
            {
                result.last_ns = static_cast<int64_t>(receive_time - state.cycle_start);
                
                if (!(state.received_mask & 2u))
                {
                    state.order_error = true;
                    ++order_errors;
                }
            }
        }
        state.received_mask |= sender_bit;
        result.received = state.received_mask;
        if (!timed_mode && packet.id == config.nodes && config.id == 1)
        {
            result.last_ns = static_cast<int64_t>(receive_time - state.cycle_start);
        }
    }
}

bool CycleExchange::received_prior_nodes() const
{
    
    return (state.received_mask & prior_nodes_mask) == prior_nodes_mask;
}

bool CycleExchange::received_all_nodes() const
{
    
    return (state.received_mask | self_mask) == all_nodes_mask;
}

void CycleExchange::finish_cycle(Row& result)
{
    const auto exchange_end = now_ns();
    result.exchange_ns = static_cast<int64_t>(exchange_end - state.cycle_start);

    
    bool success = !state.order_error;
    for (unsigned node_index = 0; node_index < config.nodes; ++node_index)
    {
        if (node_index + 1 != config.id)
        {
            success = (std::memcmp(state.data[node_index].data(),
                                   expected_data[node_index].data(), config.size) == 0) &&
                      success;
        }
    }

    if (timed_mode)
    {
        
        
        uint64_t sum = 0;
        for (unsigned round = 0; round < work_rounds; ++round)
        {
            uint64_t partial_sum = 0;
            for (unsigned node_index = 0; node_index < config.nodes; ++node_index)
            {
                if (node_index + 1 != config.id)
                {
                    unsigned byte_index = 0;
                    for (; byte_index + 8 <= config.size; byte_index += 8)
                    {
                        uint64_t word;
                        std::memcpy(&word, state.data[node_index].data() + byte_index, 8);
                        partial_sum += word;
                    }
                    for (; byte_index < config.size; ++byte_index)
                    {
                        partial_sum += state.data[node_index][byte_index];
                    }
                }
            }
            
            sum = (sum << 1) | (sum >> 63);
            sum += partial_sum + round;
        }
        
        work_digest += sum ^ state.cycle_number;
    }

    const auto processing_end = now_ns();
    result.processing_ns = static_cast<int64_t>(processing_end - exchange_end);
    result.cycle_ns = static_cast<int64_t>(processing_end - state.cycle_start);
    result.complete = true;
    result.valid = success;
    state.done = true;
}

void CycleExchange::send_stop(unsigned final_cycle_number)
{
    set_packet_sequence(send_buffers[0].data(), StopFlag | final_cycle_number);
    
    for (int attempt = 0; attempt < 20; ++attempt)
    {
        network.send_packet(send_buffers[0].data(), packet_lengths[0]);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

}
