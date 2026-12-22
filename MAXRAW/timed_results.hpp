#pragma once
#include "common.hpp"
#include <fstream>

namespace cs
{

constexpr uint64_t GoalNs = 120000;
constexpr unsigned HistBins = 1001;
constexpr unsigned MaxMinutes = 10;
constexpr unsigned AfterWindow = 15;


constexpr unsigned ValidFlag = 1;
constexpr unsigned SentFlag = 2;
constexpr unsigned FailedFlag = 4;
constexpr unsigned GoalLateFlag = 8;
constexpr unsigned MinuteShift = 4;

enum Metric { SendTime, ExchangeTime, ProcessingTime, CycleTime, MetricCount };


struct Stats
{
    uint64_t sample_count = 0;
    uint64_t sum = 0;
    uint64_t minimum = UINT64_MAX;
    uint64_t maximum = 0;

    void add(uint64_t value);
};

struct Bucket
{
    uint64_t attempts = 0, valid = 0, failed = 0, late = 0, goal_late = 0, sent = 0,
             finished = 0;
    Stats metric[MetricCount];
    void add(const Row& row, bool good, bool fail, bool is_late, bool is_goal_late);
};


class TimedResults
{
    const Config& config;
    const unsigned capacity;
    std::vector<uint8_t> evidence;
    std::vector<uint8_t> completion;
#ifdef CS_TIMED_CSV
    std::vector<std::array<int64_t, MetricCount>> exact_times;
#endif
    std::ofstream output;
    std::array<std::array<uint64_t, HistBins>, MetricCount> hist{};
    Stats last3, first2, delta23, wait_prior;
    uint64_t missed = 0, send_failed = 0;
    std::array<Bucket, MaxMinutes> minutes{};
    uint64_t tail = 0;

    void save_histogram() const;
    void print_stage(const char* name, const Stats& metric_stats) const;
#ifdef CS_TIMED_CSV
    void save_exact_times() const;
#endif

public:
    Bucket total;
    unsigned logged = 0;

    TimedResults(const Config& config, unsigned capacity);
    void record_cycle(const Row& row, unsigned minute_index);
    void record_completion(unsigned cycle_number, unsigned minute_index);
    void count_completion(unsigned minute_index, const Row& row);
    void save_minutes(unsigned seconds) const;
    void save_evidence();
    void print_summary(uint64_t datagrams, uint64_t order_errors, uint64_t work_digest) const;
};

}
