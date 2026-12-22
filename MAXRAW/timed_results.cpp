#include "timed_results.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace cs
{

void Stats::add(uint64_t value)
{
    ++sample_count;
    sum += value;
    minimum = std::min(minimum, value);
    maximum = std::max(maximum, value);
}

void Bucket::add(const Row& row, bool good, bool fail, bool is_late, bool is_goal_late)
{
    ++attempts;
    valid += good;
    failed += fail;
    late += is_late;
    goal_late += is_goal_late;
    sent += row.sent;

    
    if (good)
    {
        metric[SendTime].add(row.send_ns);
        metric[ExchangeTime].add(row.exchange_ns);
        metric[ProcessingTime].add(row.processing_ns);
        metric[CycleTime].add(row.cycle_ns);
    }
}

TimedResults::TimedResults(const Config& settings, unsigned max_cycles)
    : config(settings),
      capacity(max_cycles),
      evidence(capacity, 0),
      completion(config.id == 1 ? capacity : 0, 255),
#ifdef CS_TIMED_CSV
      exact_times(capacity),
#endif
      output(config.output, std::ios::binary)
      {
    if (!output)
    {
        throw std::runtime_error("cannot open evidence");
    }
}

void TimedResults::record_cycle(const Row& row, unsigned minute_index)
{
    const bool good = row.sent && row.complete && row.valid;
    const bool late = good && row.cycle_ns > int64_t(DeadlineNs);
    const bool fail = !good || (config.id == 1 && late);
    const bool goal_late = good && row.cycle_ns > int64_t(GoalNs);

    total.add(row, good, fail, late, goal_late);
    if (config.id == 1)
    {
        minutes[minute_index].add(row, good, fail, late, goal_late);
    }
    missed += !good;
    send_failed += !row.sent;

    if (good && config.id == 1)
    {
        last3.add(row.last_ns);
        if (row.peer2_ns >= 0 && row.last_ns >= row.peer2_ns)
        {
            first2.add(row.peer2_ns);
            delta23.add(row.last_ns - row.peer2_ns);
        }
    }
    if (good && config.id != 1 && row.prior_ns >= 0)
    {
        wait_prior.add(row.prior_ns);
    }
    if (good)
    {
        const int64_t measured_times[] = {row.send_ns, row.exchange_ns,
                                          row.processing_ns, row.cycle_ns};
        for (unsigned metric_index = 0; metric_index < MetricCount; ++metric_index)
        {
            const auto time_us = uint64_t(measured_times[metric_index]) / 1000;
            const auto bin = std::min<uint64_t>(HistBins - 1, time_us);
            ++hist[metric_index][bin];
        }
    }

    
    const unsigned flags = unsigned(good) * ValidFlag | unsigned(row.sent) * SentFlag |
                           unsigned(fail) * FailedFlag | unsigned(goal_late) * GoalLateFlag |
                           (minute_index << MinuteShift);

    if (logged >= capacity)
    {
        throw std::runtime_error("evidence capacity exceeded");
    }
#ifdef CS_TIMED_CSV
    exact_times[logged] = {row.send_ns, row.exchange_ns, row.processing_ns, row.cycle_ns};
#endif
    evidence[logged++] = static_cast<uint8_t>(flags);
}

void TimedResults::record_completion(unsigned cycle_number, unsigned minute_index)
{
    completion[cycle_number - 1] = static_cast<uint8_t>(minute_index);
}

void TimedResults::count_completion(unsigned minute_index, const Row& row)
{
    if (row.complete && row.valid && row.sent)
    {
        if (minute_index < MaxMinutes)
        {
            ++minutes[minute_index].finished;
        }
        else
        {
            ++tail;
        }
    }
}

void TimedResults::save_minutes(unsigned seconds) const
{
    std::ofstream csv(config.output + ".minutes.csv");
    if (!csv)
    {
        throw std::runtime_error("cannot open minute CSV");
    }
    csv << "minute,attempts,valid_by_start,failed_by_start,master_sends,valid_completed_in_"
           "window,cycle_min_us,cycle_avg_us,cycle_max_us,late_valid\n";
    for (unsigned minute_index = 0; minute_index < (seconds + 59) / 60; ++minute_index)
    {
        const auto& bucket = minutes[minute_index];
        const auto& metric_stats = bucket.metric[CycleTime];
        csv << minute_index + 1 << ',' << bucket.attempts << ',' << bucket.valid << ','
            << bucket.failed << ',' << bucket.sent << ',' << bucket.finished << ',';
        if (metric_stats.sample_count)
        {
            csv << metric_stats.minimum / 1000.0 << ','
                << metric_stats.sum / (1000.0 * metric_stats.sample_count) << ','
                << metric_stats.maximum / 1000.0;
        }
        else
        {
            csv << ",,";
        }
        csv << ',' << bucket.late << '\n';
    }
    csv.flush();
    if (!csv)
    {
        throw std::runtime_error("minute CSV write failed");
    }
    std::cout << "VALID_FINISHED_AFTER_WINDOW " << tail << '\n';
}

void TimedResults::save_evidence()
{
    output.write(reinterpret_cast<const char*>(evidence.data()), logged);
    output.flush();
    if (!output)
    {
        throw std::runtime_error("evidence write failed");
    }
    if (config.id == 1)
    {
        std::ofstream finished(config.output + ".completion.bin", std::ios::binary);
        finished.write(reinterpret_cast<const char*>(completion.data()), logged);
        finished.flush();
        if (!finished)
        {
            throw std::runtime_error("completion evidence write failed");
        }
    }
#ifdef CS_TIMED_CSV
    save_exact_times();
#endif
    save_histogram();
}

#ifdef CS_TIMED_CSV
void TimedResults::save_exact_times() const
{
    std::ofstream cycles(config.output + ".cycles.csv");
    if (!cycles)
    {
        throw std::runtime_error("cannot open cycle CSV");
    }
    cycles << "run,seq,id,sent,valid,failed,send_ns,exchange_ns,processing_ns,cycle_ns\n";
    for (unsigned i = 0; i < logged; ++i)
    {
        const auto& times = exact_times[i];
        const unsigned flags = evidence[i];
        cycles << config.run << ',' << i + 1 << ',' << config.id << ',' << bool(flags & SentFlag) << ','
               << bool(flags & ValidFlag) << ',' << bool(flags & FailedFlag) << ','
               << times[SendTime] << ',' << times[ExchangeTime] << ','
               << times[ProcessingTime]
               << ',' << times[CycleTime] << '\n';
    }
    cycles.flush();
    if (!cycles)
    {
        throw std::runtime_error("cycle CSV write failed");
    }
}
#endif

void TimedResults::save_histogram() const
{
    std::ofstream histogram(config.output + ".hist.csv");
    if (!histogram)
    {
        throw std::runtime_error("cannot open histogram");
    }
    histogram << "lower_us,send,exchange,processing,cycle\n";
    for (unsigned i = 0; i < HistBins; ++i)
    {
        histogram << i << ',' << hist[0][i] << ',' << hist[1][i] << ',' << hist[2][i] << ','
                  << hist[3][i] << '\n';
    }
    histogram.flush();
    if (!histogram)
    {
        throw std::runtime_error("histogram write failed");
    }
}

void TimedResults::print_stage(const char* name, const Stats& metric_stats) const
{
    if (metric_stats.sample_count)
    {
        std::cout << name << ' ' << metric_stats.minimum / 1000.0 << ' '
                  << metric_stats.sum / (1000.0 * metric_stats.sample_count) << ' '
                  << metric_stats.maximum / 1000.0 << " | N " << metric_stats.sample_count << '\n';
    }
}

void TimedResults::print_summary(uint64_t datagrams, uint64_t order_errors,
                                 uint64_t work_digest) const
                                 {
    std::cout << "CONTROL_DATAGRAMS " << 0 << '\n';
    std::cout << "ORDER_ERRORS " << order_errors << " | WORK_DIGEST " << work_digest << "\n";
    std::cout << "GOAL_120_LATE_VALID " << total.goal_late << " | DEADLINE_200_LATE_VALID "
              << total.late << "\n";
    if (config.id == 1 && last3.sample_count)
    {
        std::cout << "LAST_FROM_3_US " << last3.minimum / 1000.0 << ' '
                  << last3.sum / (1000.0 * last3.sample_count) << ' ' << last3.maximum / 1000.0 << "\n";
    }
    print_stage("FIRST_2_US", first2);
    print_stage("DELTA_2_TO_3_US", delta23);
    print_stage("WAIT_PRIOR_US", wait_prior);
    std::cout << "INCOMPLETE_OR_INVALID " << missed << " | NOT_SENT " << send_failed
              << " | ON_TIME_LOCAL " << total.valid - total.late << " | LATE_LOCAL " << total.late
              << '\n';
    std::cout << "DATA_DATAGRAMS " << datagrams << " | LOCAL_LATE_VALID " << total.late << '\n';
    std::cout << "ATTEMPTS " << total.attempts << " | SENT " << total.sent << " | VALID "
              << total.valid << " | FAILED " << total.failed << "\nMetric MIN AVG MAX (us)\n";
    const char* names[] = {"send", "exchange", "processing", "cycle"};
    for (unsigned i = 0; i < MetricCount; ++i)
    {
        const auto& metric_stats = total.metric[i];
        if (metric_stats.sample_count)
        {
            std::cout << names[i] << ' ' << metric_stats.minimum / 1000.0 << ' '
                      << metric_stats.sum / (1000.0 * metric_stats.sample_count) << ' '
                      << metric_stats.maximum / 1000.0 << '\n';
        }
    }
}

}
