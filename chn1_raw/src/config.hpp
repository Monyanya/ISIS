#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace comm_poc {

// Maximum supported controllers. The active count is Config::node_count
// (2..10); the default configuration still uses all ten.
constexpr uint8_t kMaxNodes = 10;

enum class Role {
    Node,      // sender + receiver
    Sender,    // sender only
    Receiver,  // receiver only
};

const char* role_name(Role role);

struct Config {
    Role role = Role::Node;
    uint8_t node_id = 0;
    int node_count = 10;  // active nodes in this run; 2..10
    bool node_count_set = false;  // distinguishes default 10 from explicit --node-count

    std::string group = "239.0.0.1";
    uint16_t port = 5000;
    std::string iface;  // empty = let the kernel choose the multicast route

    int period_ms = 20;
    int duration_s = 5;
    int payload_bytes = 64;
    int drop_tx_every = 0;  // fault injection: skip every Nth generated message (0 = off)

    int ttl = 1;
    bool loop = true;  // required for a single-host cluster

    bool busy_poll = false;
    int busy_poll_us = 50;

    int start_delay_ms = 500;
    std::optional<int64_t> start_at_ms;  // Unix epoch ms; used to start all nodes together
    int stats_interval_ms = 1000;
    int drain_ms = 300;

    int rcvbuf = 4 * 1024 * 1024;
    int sndbuf = 1 * 1024 * 1024;

    // timing_poc options (accepted by the shared CLI parser).
    int iterations = 100000;
    int warmup = 1000;
    int process_ms = 1;
    int exchange_timeout_ms = 50;
    int progress_every = 10000;
    std::string out_dir = "timing_out";
    std::string clock = "monotonic";
    bool use_ptp = false;  // timing_poc: stub, switch to CLOCK_REALTIME

    // chain_poc (three-node strict chain)
    int chain_role = 0;       // 1 = computer 1, 2 = computer 2, 3 = computer 3
    std::string transport = "af_packet";
    std::string peer_dir = "config";
    int chain_payload_size = 1024;  // DATA payload bytes (1..1400)
    int cpu = -1;             // -1 = no affinity
    int process_iters = 4;   // real processing workload, no sleeps
    int cycle_timeout_us = 2000;
    int ready_timeout_ms = 3000;
    int csv_every = 50;      // write every Nth cycle to chain_samples.csv
    bool stop_on_over_200us = true;  // abort the whole chain on one bad cycle
    bool spin = true;         // busy-spin receive; false = 1 ms poll timeout
    int rt_priority = 0;      // 0 = do not request SCHED_FIFO

    bool quiet = false;
    bool help = false;
    bool crash_test = false;  // explicit demo only; never enabled by default
};

// Loads defaults, then an optional config file, then command-line overrides.
// Throws std::runtime_error with a human-readable message on invalid input.
Config parse_cli(int argc, char** argv);

// Loads and validates a key=value config file. Used by parse_cli and exposed
// for tests / other frontends.
Config load_config(const std::string& path);

// Exposed for tests / documentation. Throws on unknown keys.
void apply_config_file(const std::string& path, Config& cfg);

void print_usage(const char* argv0);

}  // namespace comm_poc
