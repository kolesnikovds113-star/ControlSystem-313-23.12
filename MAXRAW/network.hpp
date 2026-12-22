
#pragma once
#include <array>
#include <algorithm>
#include <cstddef>
#include <cstdint>
namespace cs::raw
{

constexpr uint16_t EtherType = 0x88B6; 
constexpr unsigned LinkHeader = 16; 
constexpr unsigned MinFrame = 60;    
constexpr unsigned MaxBody = 1486;   
using Link = std::array<uint8_t, LinkHeader>;

inline Link header(const uint8_t* mac)
{
    Link link_header{};
    std::fill_n(link_header.begin(), 6, 255);
    std::copy_n(mac, 6, link_header.begin() + 6);
    link_header[12] = EtherType >> 8;
    link_header[13] = EtherType & 255;
    return link_header;
}
inline void set_length(Link& link_header, unsigned body_length)
{
    link_header[14] = uint8_t(body_length >> 8);
    link_header[15] = uint8_t(body_length);
}

inline int length(const Link& link_header, unsigned frame_length, unsigned capacity, const uint8_t* own_mac = nullptr)
{
    if (frame_length < LinkHeader ||
        (!std::all_of(
             link_header.begin(), link_header.begin() + 6, [](uint8_t byte)
             {
                 return byte == 255;
             }) &&
         (!own_mac || !std::equal(link_header.begin(), link_header.begin() + 6, own_mac))) ||
        link_header[12] != (EtherType >> 8) || link_header[13] != (EtherType & 255))
        {
        return 0;
    }
    const unsigned body_length = (unsigned(link_header[14]) << 8) | link_header[15];
    if (!body_length || body_length > MaxBody || body_length > capacity || frame_length < LinkHeader + body_length ||
        frame_length > std::max(MinFrame, LinkHeader + body_length))
        {
        return 0;
    }
    return int(body_length);
}
}

#include <linux/if_packet.h>
#include <cstring>
namespace cs::raw
{


inline int read_ring_frame(const uint8_t* frame, unsigned stride, uint8_t* output, unsigned capacity,
                           const uint8_t* own_mac, int ifindex, std::array<uint8_t, 6>& source)
                           {
    constexpr unsigned address_offset = TPACKET_ALIGN(sizeof(tpacket2_hdr));
    if (stride < address_offset + sizeof(sockaddr_ll))
    {
        return 0;
    }
    tpacket2_hdr frame_header{};
    sockaddr_ll address{};
    std::memcpy(&frame_header, frame, sizeof frame_header);
    std::memcpy(&address, frame + address_offset, sizeof address);
    if (address.sll_pkttype == PACKET_OUTGOING || address.sll_ifindex != ifindex ||
        frame_header.tp_snaplen != frame_header.tp_len ||
        frame_header.tp_mac < address_offset + sizeof address ||
        frame_header.tp_mac > stride ||
        frame_header.tp_snaplen > stride - frame_header.tp_mac || frame_header.tp_snaplen < LinkHeader)
        {
        return 0;
    }
    Link link{};
    std::memcpy(link.data(), frame + frame_header.tp_mac, link.size());
    if (std::equal(link.begin() + 6, link.begin() + 12, own_mac))
    {
        return 0;
    }
    const int body_length = length(link, frame_header.tp_snaplen, capacity, own_mac);
    if (body_length > 0)
    {
        std::memcpy(output, frame + frame_header.tp_mac + LinkHeader, unsigned(body_length));
        std::copy_n(link.begin() + 6, 6, source.begin());
    }
    return body_length;
}
}
