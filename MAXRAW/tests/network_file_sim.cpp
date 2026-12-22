


#include "common.hpp"
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <system_error>

namespace cs
{
namespace
{
constexpr unsigned QueueSize = 128;

struct Slot
{
    unsigned size;
    uint8_t bytes[Header + Chunk];
};



struct Queue
{
    unsigned head;
    unsigned tail;
    Slot slots[QueueSize];
};
struct Mailboxes
{
    Queue queue[MaxNodes][MaxNodes];
};

Mailboxes* mailboxes = nullptr;
Config settings;
std::ofstream trace;


void log_event(char operation, const uint8_t* data, unsigned length)
{
    Packet packet{};
    if (trace && decode(data, length, packet) && packet.seq <= 32)
    {
        trace << now_ns() << ' ' << operation << ' ' << packet.seq << ' ' << packet.id << '\n';
    }
}
}

uint64_t now_ns()
{
    timespec timestamp{};
    clock_gettime(CLOCK_MONOTONIC_RAW, &timestamp);
    return uint64_t(timestamp.tv_sec) * 1000000000ull + timestamp.tv_nsec;
}

Network::Network(const Config& config)
{
    settings = config;
    const char* directory = std::getenv("FAST_SIM_DIR");
    if (!directory)
    {
        throw std::runtime_error("FAST_SIM_DIR missing");
    }

    
    const std::string path = std::string(directory) + "/mailboxes.bin";
    const int file = open(path.c_str(), O_RDWR | O_CREAT, 0600);
    if (file < 0)
    {
        throw std::system_error(errno, std::generic_category(), "open mailbox");
    }
    if (ftruncate(file, sizeof(Mailboxes)) < 0)
    {
        const int error = errno;
        close(file);
        throw std::system_error(error, std::generic_category(), "ftruncate");
    }
    auto* mapping = mmap(nullptr, sizeof(Mailboxes), PROT_READ | PROT_WRITE,
                         MAP_SHARED, file, 0);
    close(file);
    if (mapping == MAP_FAILED)
    {
        throw std::runtime_error("mmap mailbox failed");
    }
    mailboxes = static_cast<Mailboxes*>(mapping);
    if (const char* trace_directory = std::getenv("STRICT_SIM_TRACE_DIR"))
    {
        trace.open(std::string(trace_directory) + "/trace" + std::to_string(config.id) + ".txt");
    }
}

Network::~Network()
{
    if (mailboxes)
    {
        munmap(mailboxes, sizeof(Mailboxes));
    }
}

bool Network::send_packet(const uint8_t* data, unsigned length)
{
    if (length > Header + Chunk)
    {
        return false;
    }
    bool success = true;
    log_event('S', data, length);
    for (unsigned receiver = 1; receiver <= settings.nodes; ++receiver)
    {
        if (receiver == settings.id)
        {
            continue;
        }
        
        if (settings.id == 3 && receiver == 1 && std::getenv("STRICT_SIM_DROP_3_TO_1"))
        {
            continue;
        }
        if (settings.id == 3 && receiver == 2 && std::getenv("STRICT_SIM_DROP_3_TO_2"))
        {
            continue;
        }

        auto& queue = mailboxes->queue[settings.id - 1][receiver - 1];
        const unsigned head = __atomic_load_n(&queue.head, __ATOMIC_ACQUIRE);
        const unsigned tail = __atomic_load_n(&queue.tail, __ATOMIC_RELAXED);
        if (tail - head >= QueueSize)
        {
            success = false;
            continue;
        }
        auto& slot = queue.slots[tail % QueueSize];
        slot.size = length;
        std::memcpy(slot.bytes, data, length);
        
        __atomic_store_n(&queue.tail, tail + 1, __ATOMIC_RELEASE);
    }
    return success;
}

int Network::receive_packet(uint8_t* data, unsigned capacity)
{
    for (unsigned sender = 1; sender <= settings.nodes; ++sender)
    {
        if (sender == settings.id)
        {
            continue;
        }
        auto& queue = mailboxes->queue[sender - 1][settings.id - 1];
        const unsigned head = __atomic_load_n(&queue.head, __ATOMIC_RELAXED);
        const unsigned tail = __atomic_load_n(&queue.tail, __ATOMIC_ACQUIRE);
        if (head == tail)
        {
            continue;
        }
        auto& slot = queue.slots[head % QueueSize];
        const unsigned length = slot.size;
        if (length <= capacity)
        {
            std::memcpy(data, slot.bytes, length);
        }
        
        __atomic_store_n(&queue.head, head + 1, __ATOMIC_RELEASE);
        if (length > capacity)
        {
            return 0;
        }
        log_event('R', data, length);
        return int(length);
    }
    return -1;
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
