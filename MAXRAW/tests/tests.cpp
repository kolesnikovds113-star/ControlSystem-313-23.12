#include "network.hpp"
#include <cassert>
#include <iostream>

void test_raw()
{
    using namespace cs::raw;
    uint8_t mac[] = {1, 2, 3, 4, 5, 6};
    auto h = header(mac);
    unsigned ntest = 0;
    for (unsigned n : {1u, 24u, 25u, 43u, 44u, 45u, 1024u, 1424u, 1486u})
    {
        set_length(h, n);
        const unsigned f = std::max(MinFrame, LinkHeader + n);
        assert(length(h, f, 1486) == int(n));
        ++ntest;
        assert(length(h, LinkHeader + n - 1, 1486) == 0);
        ++ntest;
        assert(length(h, f + 1, 1486) == 0);
        ++ntest;
        assert(length(h, f, n - 1) == 0);
        ++ntest;
        auto bad = h;
        bad[12] ^= 1;
        assert(length(bad, f, 1486) == 0);
        ++ntest;
        bad = h;
        bad[0] = 0;
        assert(length(bad, f, 1486) == 0);
        ++ntest;
    }
    set_length(h, 0);
    assert(length(h, 60, 1486) == 0);
    ++ntest;
    set_length(h, 1487);
    assert(length(h, 1503, 1600) == 0);
    ++ntest;
    auto uni = header(mac);
    set_length(uni, 24);
    uint8_t dest[] = {2, 4, 6, 8, 10, 12};
    std::copy_n(dest, 6, uni.begin());
    assert(length(uni, 60, 1486, dest) == 24);
    ++ntest;
    assert(length(uni, 60, 1486, mac) == 0);
    ++ntest;
    assert(length(uni, 60, 1486) == 0);
    ++ntest;
    std::cout << ntest << " RAW framing cases passed\n";
}

#include "common.hpp"
#include <cassert>
#include <iostream>

void test_packet()
{
    using namespace cs;
    std::array<uint8_t, MaxPayload> payload{};
    for (unsigned i = 0; i < payload.size(); ++i)
    {
        payload[i] = uint8_t(i * 13 + 17);
    }
    std::array<uint8_t, Header + Chunk> bytes{};
    for (unsigned size : {1000u, 1400u, 1401u, 50000u})
    {
        Config c;
        c.id = 2;
        c.nodes = 4;
        c.run = 123;
        c.size = size;
        for (unsigned k = 0; k < parts(size); ++k)
        {
            auto n = encode(bytes.data(), c, 19, k, payload.data());
            Packet p{};
            assert(decode(bytes.data(), n, p));
            assert(p.run == 123 && p.seq == 19 && p.id == 2 && p.nodes == 4 && p.size == size &&
                   p.part == k);
            for (unsigned j = 0; j < p.length; ++j)
            {
                assert(p.data[j] == payload[k * Chunk + j]);
            }
            set_packet_sequence(bytes.data(), 20);
            assert(decode(bytes.data(), n, p) && p.seq == 20 && p.part == k);
            assert(!decode(bytes.data(), n - 1, p));
            assert(!decode(bytes.data(), Header - 1, p));
            bytes[0] ^= 1;
            assert(!decode(bytes.data(), n, p));
            bytes[0] ^= 1;
            bytes[13] = 0;
            assert(!decode(bytes.data(), n, p));
        }
    }
    Config c;
    c.id = 1;
    c.nodes = 3;
    c.run = 123;
    c.size = 1000;
    Packet p{};
    auto len = encode_control(bytes.data(), c, 19, Start);
    assert(len == Header && decode(bytes.data(), len, p) && p.kind == Start && p.length == 0);
    assert(!decode(bytes.data(), len + 1, p));
    assert(!decode(bytes.data(), len - 1, p));
    encode_control(bytes.data(), c, 19, Done);
    assert(!decode(bytes.data(), len, p));
    c.id = 2;
    encode_control(bytes.data(), c, 19, Done);
    assert(decode(bytes.data(), len, p) && p.kind == Done && p.id == 2);
    encode_control(bytes.data(), c, 19, Start);
    assert(!decode(bytes.data(), len, p));
    encode_control(bytes.data(), c, 0x80000001u, Done);
    assert(!decode(bytes.data(), len, p));
    encode_control(bytes.data(), c, 19, 42);
    assert(!decode(bytes.data(), len, p));
    std::cout << "Control frame tests passed\n";
    std::cout << "Packet tests passed (1000/1400/1401/50000 bytes; malformed headers and truncated "
                 "data)\n";
}

#include "network.hpp"
#include <cassert>
#include <iostream>
using namespace cs::raw;

void test_ring()
{
    std::array<uint8_t, 2048> frame{};
    std::array<uint8_t, 100> out{};
    std::array<uint8_t, 6> src{1, 2, 3, 4, 5, 6}, own{6, 5, 4, 3, 2, 1}, got{};
    tpacket2_hdr h{};
    h.tp_mac = 64;
    h.tp_len = h.tp_snaplen = 60;
    sockaddr_ll a{};
    a.sll_ifindex = 7;
    a.sll_pkttype = PACKET_BROADCAST;
    auto l = header(src.data());
    set_length(l, 32);
    std::memcpy(frame.data() + TPACKET_ALIGN(sizeof h), &a, sizeof a);
    std::memcpy(frame.data() + 64, l.data(), l.size());
    std::fill_n(frame.data() + 64 + l.size(), 32, 42);
    auto test = [&]()
    {
        std::memcpy(frame.data(), &h, sizeof h);
        return read_ring_frame(frame.data(), frame.size(), out.data(), out.size(), own.data(), 7,
                               got);
    };
    assert(test() == 32 && got == src && out[31] == 42);
    h.tp_snaplen = 59;
    assert(test() == 0);
    h.tp_snaplen = 60;
    h.tp_mac = 2040;
    assert(test() == 0);
    h.tp_mac = 64;
    h.tp_len = h.tp_snaplen = 8;
    assert(test() == 0);
    h.tp_len = h.tp_snaplen = 60;
    a.sll_pkttype = PACKET_OUTGOING;
    std::memcpy(frame.data() + TPACKET_ALIGN(sizeof h), &a, sizeof a);
    assert(test() == 0);
    a.sll_pkttype = PACKET_BROADCAST;
    a.sll_ifindex = 9;
    std::memcpy(frame.data() + TPACKET_ALIGN(sizeof h), &a, sizeof a);
    assert(test() == 0);
    std::cout << "6 synthetic RX ring frame checks passed\n";
}

int main()
{
    test_raw();
    test_packet();
    test_ring();
}
