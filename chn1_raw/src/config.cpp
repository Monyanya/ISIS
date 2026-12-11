#include "config.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace comm_poc {
namespace {

std::string trim(std::string s) {
    auto not_space = [](unsigned char c) { return !std::isspace(c); };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), not_space));
    s.erase(std::find_if(s.rbegin(), s.rend(), not_space).base(), s.end());
    return s;
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

long long parse_ll(const std::string& value, const std::string& what) {
    if (value.empty()) {
        throw std::runtime_error(what + ": empty value");
    }
    std::size_t pos = 0;
    long long result = 0;
    try {
        result = std::stoll(value, &pos, 10);
    } catch (const std::exception&) {
        throw std::runtime_error(what + ": not an integer: '" + value + "'");
    }
    if (pos != value.size()) {
        throw std::runtime_error(what + ": trailing characters in '" + value + "'");
    }
    return result;
}

int parse_int(const std::string& value, const std::string& what, int lo, int hi) {
    const long long v = parse_ll(value, what);
    if (v < lo || v > hi) {
        throw std::runtime_error(what + ": value " + std::to_string(v) +
                                 " outside [" + std::to_string(lo) + ", " +
                                 std::to_string(hi) + "]");
    }
    return static_cast<int>(v);
}

bool parse_bool(const std::string& value, const std::string& what) {
    const std::string v = lower(trim(value));
    if (v == "1" || v == "true" || v == "yes" || v == "on") {
        return true;
    }
    if (v == "0" || v == "false" || v == "no" || v == "off") {
        return false;
    }
    throw std::runtime_error(what + ": expected 0/1/true/false, got '" + value + "'");
}

Role parse_role(const std::string& value) {
    const std::string v = lower(trim(value));
    if (v == "node") {
        return Role::Node;
    }
    if (v == "sender" || v == "tx") {
        return Role::Sender;
    }
    if (v == "receiver" || v == "rx") {
        return Role::Receiver;
    }
    throw std::runtime_error("role: expected node, sender or receiver, got '" + value + "'");
}

void apply_kv(const std::string& raw_key, const std::string& raw_value, Config& cfg) {
    const std::string key = lower(trim(raw_key));
    const std::string value = trim(raw_value);

    if (key.empty()) {
        throw std::runtime_error("empty key in config file");
    }
    // Used by run_cluster.sh, not by a single process.
    if (key == "node_ids" || key == "hosts" || key == "remote_dir" ||
        key == "timing_period_ms") {
        return;
    }

    if (key == "role") {
        cfg.role = parse_role(value);
    } else if (key == "node_id" || key == "node-id") {
        cfg.node_id = static_cast<uint8_t>(parse_int(value, key, 0, kMaxNodes - 1));
    } else if (key == "node_count" || key == "node-count") {
        cfg.node_count = parse_int(value, key, 2, kMaxNodes);
        cfg.node_count_set = true;
    } else if (key == "group" || key == "multicast_group") {
        cfg.group = value;
    } else if (key == "port") {
        cfg.port = static_cast<uint16_t>(parse_int(value, key, 1, 65535));
    } else if (key == "iface" || key == "interface") {
        cfg.iface = value;
    } else if (key == "period_ms") {
        cfg.period_ms = parse_int(value, key, 1, 60000);
    } else if (key == "duration_s") {
        cfg.duration_s = parse_int(value, key, 1, 86400);
    } else if (key == "payload_bytes" || key == "payload") {
        cfg.payload_bytes = parse_int(value, key, 0, 1400);
    } else if (key == "drop_tx_every") {
        cfg.drop_tx_every = parse_int(value, key, 0, 1000000);
    } else if (key == "ttl") {
        cfg.ttl = parse_int(value, key, 0, 255);
    } else if (key == "loop" || key == "multicast_loop") {
        cfg.loop = parse_bool(value, key);
    } else if (key == "busy_poll") {
        cfg.busy_poll = parse_bool(value, key);
    } else if (key == "busy_poll_us") {
        cfg.busy_poll_us = parse_int(value, key, 0, 1000000);
    } else if (key == "start_delay_ms") {
        cfg.start_delay_ms = parse_int(value, key, 0, 3600000);
    } else if (key == "start_at_ms") {
        const long long v = parse_ll(value, key);
        cfg.start_at_ms = (v > 0) ? std::optional<int64_t>(v) : std::nullopt;
    } else if (key == "stats_interval_ms") {
        cfg.stats_interval_ms = parse_int(value, key, 50, 3600000);
    } else if (key == "drain_ms") {
        cfg.drain_ms = parse_int(value, key, 0, 60000);
    } else if (key == "rcvbuf") {
        cfg.rcvbuf = parse_int(value, key, 65536, 1024 * 1024 * 1024);
    } else if (key == "sndbuf") {
        cfg.sndbuf = parse_int(value, key, 65536, 1024 * 1024 * 1024);
    } else if (key == "iterations") {
        cfg.iterations = parse_int(value, key, 1, 10000000);
    } else if (key == "warmup") {
        cfg.warmup = parse_int(value, key, 0, 10000000);
    } else if (key == "process_ms") {
        cfg.process_ms = parse_int(value, key, 0, 10000);
    } else if (key == "exchange_timeout_ms") {
        cfg.exchange_timeout_ms = parse_int(value, key, 1, 60000);
    } else if (key == "progress_every") {
        cfg.progress_every = parse_int(value, key, 1, 1000000000);
    } else if (key == "out_dir") {
        cfg.out_dir = value;
    } else if (key == "clock") {
        cfg.clock = value;
    } else if (key == "use_ptp") {
        cfg.use_ptp = parse_bool(value, key);
    } else if (key == "transport") {
        if (value != "af_packet") {
            throw std::runtime_error("config key transport must be af_packet");
        }
        cfg.transport = value;
    } else if (key == "chain_role" || key == "chain-role") {
        cfg.chain_role = parse_int(value, key, 1, kMaxNodes);
    } else if (key == "chain_payload_size" || key == "chain-payload-size" ||
               key == "payload_size") {
        cfg.chain_payload_size = parse_int(value, key, 1, 1400);
    } else if (key == "cpu") {
        cfg.cpu = parse_int(value, key, 0, 255);
    } else if (key == "process_iters" || key == "process-iters") {
        cfg.process_iters = parse_int(value, key, 1, 10000000);
    } else if (key == "cycle_timeout_us" || key == "cycle-timeout-us") {
        cfg.cycle_timeout_us = parse_int(value, key, 100, 60000000);
    } else if (key == "ready_timeout_ms" || key == "ready-timeout-ms") {
        cfg.ready_timeout_ms = parse_int(value, key, 0, 60000);
    } else if (key == "csv_every" || key == "csv-every") {
        cfg.csv_every = parse_int(value, key, 1, 1000000);
    } else if (key == "stop_on_over_200us" || key == "stop-on-over-200us") {
        cfg.stop_on_over_200us = parse_bool(value, key);
    } else if (key == "spin") {
        cfg.spin = parse_bool(value, key);
    } else if (key == "rt_priority" || key == "rt-priority") {
        cfg.rt_priority = parse_int(value, key, 0, 99);
    } else if (key == "quiet") {
        cfg.quiet = parse_bool(value, key);
    } else {
        throw std::runtime_error("unknown config key: '" + key + "'");
    }
}

void validate(Config& cfg) {
    if (cfg.node_id >= kMaxNodes) {
        throw std::runtime_error("node_id must be in 0.." + std::to_string(kMaxNodes - 1));
    }
    if (cfg.node_count < 2 || cfg.node_count > kMaxNodes) {
        throw std::runtime_error("node_count must be in 2.." + std::to_string(kMaxNodes));
    }
    if (cfg.node_id >= cfg.node_count) {
        throw std::runtime_error("node_id must be less than node_count");
    }
    if (cfg.group.empty()) {
        throw std::runtime_error("group must not be empty");
    }
    if (cfg.port == 0) {
        throw std::runtime_error("port must be in 1..65535");
    }
    if (cfg.payload_bytes < 0 || cfg.payload_bytes > 1400) {
        throw std::runtime_error("payload_bytes must be in 0..1400");
    }
    if (cfg.period_ms <= 0) {
        throw std::runtime_error("period_ms must be positive");
    }
    if (cfg.duration_s <= 0) {
        throw std::runtime_error("duration_s must be positive");
    }
    if (cfg.iterations <= 0) {
        throw std::runtime_error("iterations must be positive");
    }
    if (cfg.warmup < 0) {
        throw std::runtime_error("warmup must not be negative");
    }
    if (cfg.process_ms < 0) {
        throw std::runtime_error("process_ms must not be negative");
    }
    if (cfg.exchange_timeout_ms <= 0) {
        throw std::runtime_error("exchange_timeout_ms must be positive");
    }
    if (cfg.out_dir.empty()) {
        throw std::runtime_error("out_dir must not be empty");
    }
    if (cfg.clock.empty()) {
        throw std::runtime_error("clock must not be empty");
    }
}

std::string arg_value(const std::vector<std::string>& args, std::size_t& i,
                      const std::string& name) {
    if (i + 1 >= args.size()) {
        throw std::runtime_error("option " + name + " requires a value");
    }
    ++i;
    return args[i];
}

}  // namespace

const char* role_name(Role role) {
    switch (role) {
        case Role::Node:
            return "node";
        case Role::Sender:
            return "sender";
        case Role::Receiver:
            return "receiver";
    }
    return "unknown";
}

void apply_config_file(const std::string& path, Config& cfg) {
    std::ifstream in(path);
    if (!in) {
        throw std::runtime_error("cannot open config file: " + path);
    }
    std::string line;
    int lineno = 0;
    while (std::getline(in, line)) {
        ++lineno;
        const auto hash = line.find('#');
        if (hash != std::string::npos) {
            line.erase(hash);
        }
        line = trim(line);
        if (line.empty()) {
            continue;
        }
        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            throw std::runtime_error(path + ":" + std::to_string(lineno) +
                                     ": expected key=value");
        }
        try {
            apply_kv(line.substr(0, eq), line.substr(eq + 1), cfg);
        } catch (const std::exception& e) {
            throw std::runtime_error(path + ":" + std::to_string(lineno) + ": " + e.what());
        }
    }
}

Config load_config(const std::string& path) {
    Config cfg;
    apply_config_file(path, cfg);
    validate(cfg);
    return cfg;
}

Config parse_cli(int argc, char** argv) {
    Config cfg;

    // Support both "--key value" and "--key=value".
    std::vector<std::string> args;
    args.reserve(static_cast<std::size_t>(argc));
    for (int i = 0; i < argc; ++i) {
        std::string a = argv[i];
        if (a.rfind("--", 0) == 0) {
            const auto eq = a.find('=');
            if (eq != std::string::npos) {
                args.push_back(a.substr(0, eq));
                args.push_back(a.substr(eq + 1));
                continue;
            }
        }
        args.push_back(std::move(a));
    }

    // Config file is loaded first, before command-line overrides.
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--config") {
            if (i + 1 >= args.size()) {
                throw std::runtime_error("--config requires a path");
            }
            cfg = load_config(args[i + 1]);
            ++i;
        }
    }

    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "--help" || a == "-h") {
            cfg.help = true;
        } else if (a == "--config") {
            ++i;  // already handled
        } else if (a == "--role") {
            cfg.role = parse_role(arg_value(args, i, a));
        } else if (a == "--node-id") {
            cfg.node_id = static_cast<uint8_t>(
                parse_int(arg_value(args, i, a), a, 0, kMaxNodes - 1));
        } else if (a == "--node-count") {
            cfg.node_count = parse_int(arg_value(args, i, a), a, 2, kMaxNodes);
            cfg.node_count_set = true;
        } else if (a == "--group") {
            cfg.group = arg_value(args, i, a);
        } else if (a == "--port") {
            cfg.port = static_cast<uint16_t>(
                parse_int(arg_value(args, i, a), a, 1, 65535));
        } else if (a == "--iface" || a == "--interface") {
            cfg.iface = arg_value(args, i, a);
        } else if (a == "--period-ms") {
            cfg.period_ms = parse_int(arg_value(args, i, a), a, 1, 60000);
        } else if (a == "--duration-s") {
            cfg.duration_s = parse_int(arg_value(args, i, a), a, 1, 86400);
        } else if (a == "--payload-bytes" || a == "--payload") {
            cfg.payload_bytes = parse_int(arg_value(args, i, a), a, 0, 1400);
        } else if (a == "--drop-tx-every") {
            cfg.drop_tx_every = parse_int(arg_value(args, i, a), a, 0, 1000000);
        } else if (a == "--ttl") {
            cfg.ttl = parse_int(arg_value(args, i, a), a, 0, 255);
        } else if (a == "--loop") {
            cfg.loop = parse_bool(arg_value(args, i, a), a);
        } else if (a == "--no-loop") {
            cfg.loop = false;
        } else if (a == "--busy-poll") {
            cfg.busy_poll = true;
        } else if (a == "--no-busy-poll") {
            cfg.busy_poll = false;
        } else if (a == "--busy-poll-us") {
            cfg.busy_poll_us = parse_int(arg_value(args, i, a), a, 0, 1000000);
        } else if (a == "--start-delay-ms") {
            cfg.start_delay_ms = parse_int(arg_value(args, i, a), a, 0, 3600000);
        } else if (a == "--start-at-ms") {
            const long long v = parse_ll(arg_value(args, i, a), a);
            cfg.start_at_ms = (v > 0) ? std::optional<int64_t>(v) : std::nullopt;
        } else if (a == "--stats-interval-ms") {
            cfg.stats_interval_ms = parse_int(arg_value(args, i, a), a, 50, 3600000);
        } else if (a == "--drain-ms") {
            cfg.drain_ms = parse_int(arg_value(args, i, a), a, 0, 60000);
        } else if (a == "--rcvbuf") {
            cfg.rcvbuf = parse_int(arg_value(args, i, a), a, 65536, 1024 * 1024 * 1024);
        } else if (a == "--sndbuf") {
            cfg.sndbuf = parse_int(arg_value(args, i, a), a, 65536, 1024 * 1024 * 1024);
        } else if (a == "--iterations") {
            cfg.iterations = parse_int(arg_value(args, i, a), a, 1, 10000000);
        } else if (a == "--warmup") {
            cfg.warmup = parse_int(arg_value(args, i, a), a, 0, 10000000);
        } else if (a == "--process-ms") {
            cfg.process_ms = parse_int(arg_value(args, i, a), a, 0, 10000);
        } else if (a == "--exchange-timeout-ms") {
            cfg.exchange_timeout_ms = parse_int(arg_value(args, i, a), a, 1, 60000);
        } else if (a == "--progress-every") {
            cfg.progress_every = parse_int(arg_value(args, i, a), a, 1, 1000000000);
        } else if (a == "--out-dir") {
            cfg.out_dir = arg_value(args, i, a);
        } else if (a == "--clock") {
            cfg.clock = arg_value(args, i, a);
        } else if (a == "--use-ptp") {
            cfg.use_ptp = true;
        } else if (a == "--peer-dir") {
            cfg.peer_dir = arg_value(args, i, a);
        } else if (a == "--transport") {
            const std::string value = arg_value(args, i, a);
            if (value != "af_packet") {
                throw std::runtime_error("--transport must be af_packet");
            }
            cfg.transport = value;
        } else if (a == "--chain-role") {
            cfg.chain_role = parse_int(arg_value(args, i, a), a, 1, kMaxNodes);
        } else if (a == "--payload-size" || a == "--chain-payload-size") {
            cfg.chain_payload_size = parse_int(arg_value(args, i, a), a, 1, 1400);
        } else if (a == "--cpu") {
            cfg.cpu = parse_int(arg_value(args, i, a), a, 0, 255);
        } else if (a == "--process-iters") {
            cfg.process_iters = parse_int(arg_value(args, i, a), a, 1, 10000000);
        } else if (a == "--cycle-timeout-us") {
            cfg.cycle_timeout_us = parse_int(arg_value(args, i, a), a, 100, 60000000);
        } else if (a == "--ready-timeout-ms") {
            cfg.ready_timeout_ms = parse_int(arg_value(args, i, a), a, 0, 60000);
        } else if (a == "--csv-every") {
            cfg.csv_every = parse_int(arg_value(args, i, a), a, 1, 1000000);
        } else if (a == "--stop-on-over-200us") {
            cfg.stop_on_over_200us = true;
        } else if (a == "--no-stop-on-over-200us") {
            cfg.stop_on_over_200us = false;
        } else if (a == "--spin") {
            cfg.spin = true;
        } else if (a == "--no-spin") {
            cfg.spin = false;
        } else if (a == "--rt-priority") {
            cfg.rt_priority = parse_int(arg_value(args, i, a), a, 0, 99);
        } else if (a == "--crash-test") {
            cfg.crash_test = true;
        } else if (a == "--quiet") {
            cfg.quiet = true;
        } else {
            throw std::runtime_error("unknown option: " + a +
                                     " (use --help for the list of options)");
        }
    }

    validate(cfg);
    return cfg;
}

void print_usage(const char* argv0) {
    std::cout << argv0 << " --config FILE --iface IFACE --chain-role 1|2|3 --peer-dir DIR"
              << " [--cpu N] [--duration-s N] [--out-dir DIR]\n"
              << "AF_PACKET Ethernet unicast, EtherType 0x88B5. See QUICK_START.md.\n";
}
} // namespace comm_poc
