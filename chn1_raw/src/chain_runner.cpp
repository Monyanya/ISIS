#include "chain_runner.hpp"

#include "chain_work.hpp"
#include "log.hpp"
#include "message.hpp"
#include "stop_flag.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#if defined(__i386__) || defined(__x86_64__)
#include <immintrin.h>
#endif

#include <sys/mman.h>

namespace comm_poc {

namespace {

constexpr uint64_t kNsPerMs = 1000000ULL;
constexpr uint64_t kNsPerUs = 1000ULL;
constexpr uint64_t kBudget200usNs = 200000ULL;

uint64_t now_ns() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000000000ULL +
           static_cast<uint64_t>(ts.tv_nsec);
}

int64_t realtime_ms() {
    timespec ts{};
    clock_gettime(CLOCK_REALTIME, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}

void sleep_until_mono(uint64_t deadline_ns) {
    timespec target{};
    target.tv_sec = static_cast<time_t>(deadline_ns / 1000000000ULL);
    target.tv_nsec = static_cast<long>(deadline_ns % 1000000000ULL);
    while (!g_stop_requested) {
        int rc = clock_nanosleep(CLOCK_MONOTONIC_RAW, TIMER_ABSTIME, &target, nullptr);
        if (rc == EINVAL || rc == EOPNOTSUPP) {
            const uint64_t current = now_ns();
            if (current >= deadline_ns) {
                return;
            }
            timespec rel{};
            const uint64_t delta = deadline_ns - current;
            rel.tv_sec = static_cast<time_t>(delta / 1000000000ULL);
            rel.tv_nsec = static_cast<long>(delta % 1000000000ULL);
            rc = nanosleep(&rel, nullptr);
            if (rc == 0 || errno == EINTR) {
                continue;
            }
            throw std::runtime_error(std::string("nanosleep: ") + std::strerror(errno));
        }
        if (rc == EINTR) {
            continue;
        }
        if (rc != 0) {
            throw std::runtime_error(std::string("clock_nanosleep(RAW): ") +
                                     std::strerror(rc));
        }
        return;
    }
}

double us(uint64_t ns) {
    return static_cast<double>(ns) / 1000.0;
}

}  // namespace

ChainRunner::ChainRunner(const Config& cfg, PacketTransport& socket)
    : cfg_(cfg), socket_(socket) {}

void ChainRunner::send_message(ChainType type, uint32_t cycle_id, uint64_t timestamp_ns,
                               uint64_t result_hash, uint64_t input_hash,
                               const uint8_t* payload, uint16_t payload_len) {
    try {
        const std::size_t len = kChainHeaderSize + payload_len;
        encode_chain(tx_.data(), tx_.size(), type, static_cast<uint8_t>(cfg_.chain_role),
                     cycle_id, timestamp_ns, result_hash, input_hash, payload, payload_len);
        const uint8_t* buffer = tx_.data();
        socket_.send_batch(&buffer, &len, 1);
    } catch (const std::exception& e) {
        ++send_errors_;
        if (send_errors_ <= 3 || send_errors_ % 1000 == 0) {
            log_warn(std::string("send failed: ") + e.what() +
                     " (total=" + std::to_string(send_errors_) + ")");
        }
    }
}

void ChainRunner::send_ready() {
    send_message(ChainType::Ready, 0, now_ns(), 0, 0, nullptr, 0);
}

const RxDatagram* ChainRunner::receive_one(int timeout_ms, uint64_t* receive_ns) {
    if (rx_index_ == rx_count_) {
        try {
            if (socket_.poll(timeout_ms)) {
                rx_count_ = socket_.receive(rx_batch_.data(), kRxBatch);
                rx_index_ = 0;
            }
        } catch (const std::exception& e) {
            ++receive_errors_;
            if (receive_errors_ <= 3 || receive_errors_ % 1000 == 0) {
                log_warn(std::string("receive failed: ") + e.what());
            }
            return nullptr;
        }
        if (rx_index_ == rx_count_) {
            if (cfg_.spin && timeout_ms == 0) {
#if defined(__i386__) || defined(__x86_64__)
                _mm_pause();
#elif defined(__aarch64__)
                asm volatile("yield");
#endif
            }
            return nullptr;
        }
    }
    if (receive_ns != nullptr) {
        *receive_ns = now_ns();
    }
    return &rx_batch_[rx_index_++];
}

bool ChainRunner::decode_one(const RxDatagram& datagram, DecodedChain& out) {
    const ChainDecodeStatus status =
        decode_chain(datagram.data.data(), datagram.len, out);
    if (status != ChainDecodeStatus::Ok) {
        ++malformed_;
        if (malformed_ <= 5 || malformed_ % 1000 == 0) {
            log_warn(std::string("malformed chain datagram: ") +
                     chain_decode_status_name(status) + " len=" + std::to_string(datagram.len));
        }
        return false;
    }
    return true;
}

uint64_t ChainRunner::wait_for_start() {
    if (cfg_.start_at_ms.has_value()) {
        const int64_t target_ms = *cfg_.start_at_ms;
        if (target_ms > realtime_ms() + 86400000LL)
            throw std::runtime_error("start-at-ms is >24h in future; expected Unix milliseconds, not nanoseconds");
        log_info("chain start requested at epoch_ms=" + std::to_string(target_ms) +
                 " (now=" + std::to_string(realtime_ms()) + ")");
        timespec target{};
        target.tv_sec = static_cast<time_t>(target_ms / 1000);
        target.tv_nsec = static_cast<long>((target_ms % 1000) * 1000000);
        while (!g_stop_requested) {
            if (realtime_ms() >= target_ms) {
                break;
            }
            const int rc = clock_nanosleep(CLOCK_REALTIME, TIMER_ABSTIME, &target, nullptr);
            if (rc == EINTR) {
                continue;
            }
            if (rc != 0) {
                throw std::runtime_error(std::string("clock_nanosleep(REALTIME): ") +
                                         std::strerror(rc));
            }
        }
    } else if (cfg_.start_delay_ms > 0) {
        log_info("waiting " + std::to_string(cfg_.start_delay_ms) + " ms before chain start");
        sleep_until_mono(now_ns() + static_cast<uint64_t>(cfg_.start_delay_ms) * kNsPerMs);
    }
    return now_ns();
}

void ChainRunner::maybe_progress(uint64_t cycles, uint64_t completed, uint64_t timeouts,
                                 uint64_t invalid) {
    if (cfg_.progress_every == 0 ||
        (cycles % static_cast<uint64_t>(cfg_.progress_every)) != 0) {
        return;
    }
    log_info("progress: role=" + std::to_string(cfg_.chain_role) +
             " cycles=" + std::to_string(cycles) +
             " completed=" + std::to_string(completed) +
             " timeouts=" + std::to_string(timeouts) +
             " invalid=" + std::to_string(invalid));
}

int ChainRunner::run() {
    if (cfg_.chain_role == 1) {
        const std::size_t estimated = std::max<std::size_t>(
            1000000, static_cast<std::size_t>(cfg_.duration_s) * 30000);
        stats_.samples.reserve(estimated);
    }
    if (::mlockall(MCL_CURRENT | MCL_FUTURE) == 0) {
        log_info("mlockall(MCL_CURRENT|MCL_FUTURE) enabled");
    } else {
        log_warn(std::string("mlockall failed: ") + std::strerror(errno) +
                 " (raise RLIMIT_MEMLOCK / CAP_IPC_LOCK)");
    }

    log_info("chain_poc: role=" + std::to_string(cfg_.chain_role) +
             "/" + std::to_string(cfg_.node_count) +
             " duration_s=" + std::to_string(cfg_.duration_s) +
             " clock=CLOCK_MONOTONIC_RAW" +
             " wire=Ethernet EtherType=0x88B5" +
             " iface=" + (cfg_.iface.empty() ? "<auto>" : cfg_.iface) +
             " busy_poll=" + std::to_string(cfg_.busy_poll ? 1 : 0) +
             " spin=" + std::to_string(cfg_.spin ? 1 : 0) +
             " payload_size=" + std::to_string(cfg_.chain_payload_size) +
             " process_iters=" + std::to_string(cfg_.process_iters));

    const uint64_t start_ns = wait_for_start();
    const uint64_t end_ns =
        start_ns + static_cast<uint64_t>(cfg_.duration_s) * 1000000000ULL;
    if (cfg_.chain_role == 1) {
        return run_coordinator(start_ns, end_ns);
    }
    return run_responder(start_ns, end_ns);
}

int ChainRunner::run_coordinator(uint64_t start_ns, uint64_t end_ns) {
    const int n = cfg_.node_count;
    std::array<bool, kMaxChainNodes + 1> ready{};
    int ready_count = 0;
    const uint64_t ready_deadline =
        start_ns + static_cast<uint64_t>(cfg_.ready_timeout_ms) * kNsPerMs;

    while (!g_stop_requested && now_ns() < ready_deadline) {
        const auto* packet = receive_one(cfg_.spin ? 0 : 1);
        if (!packet) {
            continue;
        }
        DecodedChain msg{};
        if (!decode_one(*packet, msg)) {
            continue;
        }
        if (msg.type == ChainType::Ready && msg.source >= 2 &&
            msg.source <= n && !ready[msg.source]) {
            ready[msg.source] = true;
            ++ready_count;
            if (ready_count == n - 1) {
                break;
            }
        }
    }
    if (ready_count != n - 1) {
        log_error("chain start aborted: READY " + std::to_string(ready_count) +
                  "/" + std::to_string(n - 1));
        return 1;
    }
    log_info("chain: all " + std::to_string(n - 1) +
             " responders READY; starting DATA cycles");

    std::error_code ec;
    std::filesystem::create_directories(cfg_.out_dir, ec);
    if (ec) {
        log_error("cannot create output dir " + cfg_.out_dir + ": " + ec.message());
        return 1;
    }
    std::ofstream csv(cfg_.out_dir + "/chain_samples.csv", std::ios::out | std::ios::trunc);
    if (!csv) {
        log_error("cannot open " + cfg_.out_dir + "/chain_samples.csv");
        return 1;
    }
    csv << "cycle_id,duration_ns,duration_us,partials_seen,result_valid,over_200us\n";
    csv.flush();

    TimingStats& stats = stats_;
    uint64_t cycles = 0;
    uint64_t completed = 0;
    uint64_t timeouts = 0;
    uint64_t invalid = 0;
    uint64_t over_200us = 0;
    bool aborted_over_budget = false;
    uint32_t first_over_200us_cycle = 0;
    uint64_t first_over_200us_ns = 0;
    uint32_t cycle_id = 1;

    while (!g_stop_requested && now_ns() < end_ns) {
        std::array<uint8_t, kChainMaxPayload> data{};
        fill_chain_data(cycle_id, static_cast<std::size_t>(cfg_.chain_payload_size),
                        data.data());
        const uint64_t t0 = now_ns();
        send_message(ChainType::Data, cycle_id, t0, 0, 0, data.data(),
                     static_cast<uint16_t>(cfg_.chain_payload_size));

        std::array<uint64_t, kMaxChainNodes + 1> received_partials{};
        std::array<bool, kMaxChainNodes + 1> partial_seen{};
        int partials_seen = 0;
        bool done = false;
        bool valid = false;
        uint64_t t1 = 0;
        const uint64_t deadline =
            std::min(end_ns, t0 + static_cast<uint64_t>(cfg_.cycle_timeout_us) * kNsPerUs);

        while (!g_stop_requested && now_ns() < deadline) {
            uint64_t receive_ns = 0;
            const auto* packet = receive_one(cfg_.spin ? 0 : 1, &receive_ns);
            if (!packet) {
                continue;
            }
            DecodedChain msg{};
            if (!decode_one(*packet, msg)) {
                continue;
            }
            if (msg.cycle_id != cycle_id || msg.source == cfg_.chain_role) {
                continue;
            }
            if (msg.type == ChainType::Result && msg.source >= 2 && msg.source < n) {
                if (!partial_seen[msg.source]) {
                    partial_seen[msg.source] = true;
                    received_partials[msg.source] = msg.result_hash;
                    ++partials_seen;
                }
            } else if (msg.type == ChainType::Final && msg.source == n) {
                t1 = receive_ns;
                done = true;
                std::array<uint64_t, kMaxChainNodes> expected{};
                for (int role = 2; role <= n; ++role) {
                    expected[static_cast<std::size_t>(role - 2)] =
                        chain_process(data.data(),
                                      static_cast<std::size_t>(cfg_.chain_payload_size),
                                      static_cast<uint64_t>(role), cfg_.process_iters);
                }
                const uint64_t expected_fold = chain_fold_partials(
                    expected.data(), static_cast<std::size_t>(n - 1));
                const uint64_t expected_final = chain_final(
                    data.data(), static_cast<std::size_t>(cfg_.chain_payload_size),
                    expected.data(), static_cast<std::size_t>(n - 1),
                    cfg_.process_iters);
                valid = msg.input_hash == expected_fold &&
                        msg.result_hash == expected_final;
                for (int role = 2; role < n; ++role) {
                    if (partial_seen[role] &&
                        received_partials[role] != expected[static_cast<std::size_t>(role - 2)]) {
                        valid = false;
                    }
                }
                break;
            }
        }

        ++cycles;
        if (!done) {
            ++timeouts;
        } else {
            const uint64_t duration = t1 - t0;
            stats.add(duration);
            ++completed;
            if (!valid) {
                ++invalid;
            }
            if (duration > kBudget200usNs) {
                ++over_200us;
                if (first_over_200us_cycle == 0) {
                    first_over_200us_cycle = cycle_id;
                    first_over_200us_ns = duration;
                }
            }
            if ((cycle_id % static_cast<uint32_t>(cfg_.csv_every)) == 0 ||
                cycle_id == 1 || cycle_id == first_over_200us_cycle) {
                csv << cycle_id << ',' << duration << ',' << std::fixed
                    << std::setprecision(3) << us(duration) << ',' << partials_seen << ','
                    << (valid ? 1 : 0) << ','
                    << (duration > kBudget200usNs ? 1 : 0) << '\n';
                csv.flush();
                // Also put the sample in node1.log. If CSV cannot be fetched
                // (permissions, same-path truncation, etc.), the log still has
                // the data needed for a fallback histogram.
                log_info("sample cycle=" + std::to_string(cycle_id) +
                         " duration_ns=" + std::to_string(duration) +
                         " partials_seen=" + std::to_string(partials_seen) +
                         " valid=" + std::to_string(valid ? 1 : 0));
            }
            if (cfg_.stop_on_over_200us && duration > kBudget200usNs) {
                aborted_over_budget = true;
                log_error("cycle " + std::to_string(cycle_id) +
                          " exceeded 200 us: " + std::to_string(duration) +
                          " ns; aborting the chain");
                send_message(ChainType::Abort, cycle_id, now_ns(), 0, 0, nullptr, 0);
                g_stop_requested = 1;
            }
        }
        maybe_progress(cycles, completed, timeouts, invalid);
        ++cycle_id;
    }

    stats.finalize();
    const double count = static_cast<double>(stats.count());
    const uint64_t p50 = stats.count() ? stats.percentile(0.50) : 0;
    const uint64_t p95 = stats.count() ? stats.percentile(0.95) : 0;
    const uint64_t p99 = stats.count() ? stats.percentile(0.99) : 0;
    const double over_ratio =
        count > 0.0 ? static_cast<double>(over_200us) / count : 0.0;

    std::ostringstream summary;
    summary << "# chain_poc summary (computer 1 = coordinator/finish timer)\n"
            << "role=1\n"
            << "node_count=" << n << '\n'
            << "responders=" << (n - 1) << '\n'
            << "duration_s=" << cfg_.duration_s << '\n'
            << "clock=CLOCK_MONOTONIC_RAW\n"
            << "payload_size=" << cfg_.chain_payload_size << '\n'
            << "process_iters=" << cfg_.process_iters << '\n'
            << "cycle_timeout_us=" << cfg_.cycle_timeout_us << '\n'
            << "busy_poll=" << (cfg_.busy_poll ? 1 : 0) << '\n'
            << "spin=" << (cfg_.spin ? 1 : 0) << '\n'
            << "cpu=" << cfg_.cpu << '\n'
            << "cycles_started=" << cycles << '\n'
            << "transport=af_packet\n"
            << "cycles_completed=" << completed << '\n'
            << "timeouts=" << timeouts << '\n'
            << "invalid_results=" << invalid << '\n'
            << "min_ns=" << stats.min_ns << '\n'
            << "max_ns=" << stats.max_ns << '\n'
            << "avg_ns=" << std::fixed << std::setprecision(3) << stats.avg_ns() << '\n'
            << "stddev_ns=" << std::fixed << std::setprecision(3) << stats.stddev_ns() << '\n'
            << "p50_ns=" << p50 << '\n'
            << "p95_ns=" << p95 << '\n'
            << "p99_ns=" << p99 << '\n'
            << "over_200us_count=" << over_200us << '\n'
            << "over_200us_ratio=" << std::fixed << std::setprecision(9) << over_ratio << '\n'
            << "aborted_over_200us=" << (aborted_over_budget ? 1 : 0) << '\n'
            << "first_over_200us_cycle=" << first_over_200us_cycle << '\n'
            << "first_over_200us_ns=" << first_over_200us_ns << '\n'
            << "malformed=" << malformed_ << '\n'
            << "receive_errors=" << receive_errors_ << '\n'
            << "send_errors=" << send_errors_ << '\n';
    const std::string summary_path = cfg_.out_dir + "/chain_summary.txt";
    std::ofstream out(summary_path, std::ios::out | std::ios::trunc);
    if (!out) {
        log_error("cannot write " + summary_path);
        return 1;
    }
    out << summary.str();
    out.flush();
    out.close();
    csv.flush();
    csv.close();
    std::cout << summary.str();
    std::cout.flush();
    return completed > 0 && invalid == 0 && !aborted_over_budget ? 0 : 1;
}

int ChainRunner::run_responder(uint64_t start_ns, uint64_t end_ns) {
    (void)start_ns;
    const int n = cfg_.node_count;
    const int role = cfg_.chain_role;
    const bool is_final = role == n;
    std::error_code ec;
    std::filesystem::create_directories(cfg_.out_dir, ec);

    send_ready();
    uint64_t next_ready = now_ns() + 100 * kNsPerMs;

    std::array<uint8_t, kChainMaxPayload> data{};
    std::size_t data_len = 0;
    uint32_t current_cycle = 0;
    bool data_ready = false;
    bool own_partial_sent = false;
    bool final_sent = false;
    std::array<uint64_t, kMaxChainNodes + 1> partials{};
    std::array<bool, kMaxChainNodes + 1> partial_seen{};
    std::array<bool, kMaxChainNodes + 1> invalid_partial{};
    uint64_t data_received = 0;
    uint64_t partials_received = 0;
    uint64_t own_partial_sent_count = 0;
    uint64_t final_sent_count = 0;
    uint64_t invalid_input = 0;

    auto reset_cycle = [&](uint32_t cycle) {
        current_cycle = cycle;
        data_ready = false;
        data_len = 0;
        own_partial_sent = false;
        final_sent = false;
        partials.fill(0);
        partial_seen.fill(false);
        invalid_partial.fill(false);
        data.fill(0);
    };

    auto maybe_send_final = [&]() {
        if (!is_final || final_sent || !data_ready || !own_partial_sent ||
            data_len == 0) {
            return;
        }
        for (int r = 2; r < n; ++r) {
            if (!partial_seen[r] || invalid_partial[r]) {
                return;
            }
        }
        std::array<uint64_t, kMaxChainNodes> all{};
        for (int r = 2; r <= n; ++r) {
            all[static_cast<std::size_t>(r - 2)] = partials[r];
        }
        const uint64_t final_hash =
            chain_final(data.data(), data_len, all.data(),
                        static_cast<std::size_t>(n - 1), cfg_.process_iters);
        const uint64_t input_hash =
            chain_fold_partials(all.data(), static_cast<std::size_t>(n - 1));
        send_message(ChainType::Final, current_cycle, now_ns(), final_hash, input_hash,
                     nullptr, 0);
        final_sent = true;
        ++final_sent_count;
    };

    while (!g_stop_requested && now_ns() < end_ns) {
        const auto* packet = receive_one(cfg_.spin ? 0 : 1);
        if (!packet) {
            if (!data_ready && now_ns() >= next_ready) {
                send_ready();
                next_ready = now_ns() + 100 * kNsPerMs;
            }
            continue;
        }
        DecodedChain msg{};
        if (!decode_one(*packet, msg)) {
            continue;
        }
        if (msg.source == role) {
            continue;
        }
        if (msg.cycle_id < current_cycle) {
            continue;
        }
        if (msg.cycle_id != current_cycle) {
            reset_cycle(msg.cycle_id);
        }

        if (msg.type == ChainType::Data && msg.source == 1) {
            if (msg.payload_len != cfg_.chain_payload_size ||
                msg.payload_len > kChainMaxPayload) {
                continue;
            }
            std::memcpy(data.data(), msg.payload, msg.payload_len);
            data_len = msg.payload_len;
            data_ready = true;
            // RESULT may arrive before DATA. Validate cached partials as soon
            // as the corresponding DATA becomes available.
            for (int r = 2; r < n; ++r) {
                if (r != role && partial_seen[r] && !invalid_partial[r] &&
                    partials[r] != chain_process(data.data(), data_len, static_cast<uint64_t>(r), cfg_.process_iters)) {
                    invalid_partial[r] = true;
                    ++invalid_input;
                }
            }
            ++data_received;
            if (!own_partial_sent) {
                const uint64_t own =
                    chain_process(data.data(), data_len, static_cast<uint64_t>(role),
                                  cfg_.process_iters);
                partials[role] = own;
                partial_seen[role] = true;
                own_partial_sent = true;
                ++own_partial_sent_count;
                if (!is_final) {
                    send_message(ChainType::Result, current_cycle, now_ns(), own, 0,
                                 nullptr, 0);
                }
            }
            maybe_send_final();
        } else if (msg.type == ChainType::Result && msg.source >= 2 &&
                   msg.source < n) {
            if (!partial_seen[msg.source]) {
                partial_seen[msg.source] = true;
                partials[msg.source] = msg.result_hash;
                ++partials_received;
            }
            if (data_ready) {
                const uint64_t expected =
                    chain_process(data.data(), data_len,
                                  static_cast<uint64_t>(msg.source), cfg_.process_iters);
                if (expected != msg.result_hash) {
                    invalid_partial[msg.source] = true;
                    ++invalid_input;
                }
            }
            maybe_send_final();
        } else if (msg.type == ChainType::Abort && msg.source == 1) {
            log_warn("coordinator requested ABORT for cycle " +
                     std::to_string(msg.cycle_id));
            g_stop_requested = 1;
            break;
        } else if (msg.type == ChainType::Final && msg.source == n) {
            // Responders receive FINAL too; validation is the coordinator's job.
            continue;
        }
    }

    std::ostringstream summary;
    summary << "# chain_poc node summary\n"
            << "role=" << role << '\n'
            << "node_count=" << n << '\n'
            << "duration_s=" << cfg_.duration_s << '\n'
            << "clock=CLOCK_MONOTONIC_RAW\n"
            << "payload_size=" << cfg_.chain_payload_size << '\n'
            << "data_received=" << data_received << '\n'
            << "own_partial_sent=" << own_partial_sent_count << '\n'
            << "partials_received=" << partials_received << '\n'
            << "final_sent=" << final_sent_count << '\n'
            << "invalid_input=" << invalid_input << '\n'
            << "malformed=" << malformed_ << '\n'
            << "receive_errors=" << receive_errors_ << '\n'
            << "send_errors=" << send_errors_ << '\n';
    const std::string path =
        cfg_.out_dir + "/chain_summary_node" + std::to_string(role) + ".txt";
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    if (out) {
        out << summary.str();
        out.flush();
        out.close();
    }
    std::cout << summary.str();
    if (data_received == 0) {
        return 1;
    }
    if (is_final && final_sent_count == 0) {
        return 1;
    }
    return 0;
}

}  // namespace comm_poc
