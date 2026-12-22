#include "common.hpp"
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <time.h>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <system_error>
#include <fstream>
#include <arpa/inet.h>
namespace cs
{
namespace
{
unsigned id, nodes;
std::string base, own;
std::ofstream trace;
void log_event(char op, const uint8_t* d, unsigned n)
{
    if (!trace.is_open())
    {
        return;
    }
    Packet p{};
    if (decode(d, n, p) && p.seq <= 32)
    {
        trace << now_ns() << ' ' << op << ' ' << p.seq << ' ' << p.id << '\n';
    }
}
sockaddr_un addr(unsigned peer)
{
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    auto path = base + "/" + std::to_string(peer);
    if (path.size() >= sizeof a.sun_path)
    {
        throw std::runtime_error("long socket path");
    }
    std::memcpy(a.sun_path, path.c_str(), path.size() + 1);
    return a;
}
}
uint64_t now_ns()
{
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC_RAW, &t);
    return uint64_t(t.tv_sec) * 1000000000ull + t.tv_nsec;
}
Network::Network(const Config& c)
{
    id = c.id;
    nodes = c.nodes;
    const char* v = std::getenv("FAST_SIM_DIR");
    if (!v)
    {
        throw std::runtime_error("FAST_SIM_DIR missing");
    }
    base = v;
    if (const char* t = std::getenv("STRICT_SIM_TRACE_DIR"))
    {
        trace.open(std::string(t) + "/trace" + std::to_string(id) + ".txt");
        if (!trace)
        {
            throw std::runtime_error("cannot open simulation trace");
        }
    }
    own = base + "/" + std::to_string(id);
    fd_ = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd_ < 0)
    {
        throw std::system_error(errno, std::generic_category(), "sim socket");
    }
    auto a = addr(id);
    if (bind(fd_, reinterpret_cast<sockaddr*>(&a), sizeof a) < 0)
    {
        int err = errno;
        close(fd_);
        throw std::system_error(err, std::generic_category(), "sim bind");
    }
}
Network::~Network()
{
    if (fd_ >= 0)
    {
        close(fd_);
        unlink(own.c_str());
    }
}

bool Network::send_packet(const uint8_t* d, unsigned n)
{
    bool ok = true;
    log_event('S', d, n);
    for (unsigned i = 1; i <= nodes; ++i)
    {
        if (i != id)
        {
            if (id == 3 && i == 1 && std::getenv("STRICT_SIM_DROP_3_TO_1"))
            {
                continue;
            }
            if (id == 3 && i == 2 && std::getenv("STRICT_SIM_DROP_3_TO_2"))
            {
                continue;
            }
            auto a = addr(i);
            ssize_t k = sendto(fd_, d, n, MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&a), sizeof a);
            if (k != ssize_t(n))
            {
                ok = false;
            }
        }
    }
    return ok;
}
void Network::remember_master()
{
}
void Network::print_socket_stats() const
{
}
bool Network::send_to_master(const uint8_t* d, unsigned n)
{

    const char* drop = std::getenv("FAST_SIM_DROP_ACK");
    if (drop && std::to_string(id) == drop)
    {
        return false;
    }
    auto a = addr(1);
    return sendto(fd_, d, n, MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&a), sizeof a) == ssize_t(n);
}

int Network::receive_packet(uint8_t* d, unsigned n)
{
    auto k = recv(fd_, d, n, MSG_TRUNC);
    if (k < 0)
    {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
        {
            return -1;
        }
        throw std::system_error(errno, std::generic_category(), "sim recv");
    }
    if (k > n)
    {
        return 0;
    }
    log_event('R', d, unsigned(k));
    return int(k);
}
}
