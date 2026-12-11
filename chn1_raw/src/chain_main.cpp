#include "chain_runner.hpp"
#include "raw_socket.hpp"
#include "config.hpp"
#include "crash_test.hpp"
#include "log.hpp"
#include "packet_transport.hpp"
#include "stop_flag.hpp"


#include <pthread.h>
#include <sched.h>

#include <cstdlib>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <exception>
#include <iostream>
#include <memory>
#include <string>

namespace {

void handle_signal(int /*signum*/) {
    comm_poc::g_stop_requested = 1;
}

void install_signal_handlers() {
    struct sigaction action {};
    action.sa_handler = &handle_signal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;
    sigaction(SIGINT, &action, nullptr);
    sigaction(SIGTERM, &action, nullptr);
}

void pin_to_cpu(int cpu) {
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    if (sched_setaffinity(0, sizeof(set), &set) != 0) {
        comm_poc::log_error("sched_setaffinity(cpu=" + std::to_string(cpu) +
                           ") failed: " + std::strerror(errno));
        std::exit(2);
    } else {
        comm_poc::log_info("CPU affinity set to cpu=" + std::to_string(cpu));
    }
}

void request_realtime(int priority) {
    sched_param param{};
    param.sched_priority = priority;
    const int rc = pthread_setschedparam(pthread_self(), SCHED_FIFO, &param);
    if (rc != 0) {
        comm_poc::log_warn("SCHED_FIFO priority " + std::to_string(priority) +
                           " not granted: " + std::strerror(rc) +
                           " (run as root / check RLIMIT_RTPRIO)");
    } else {
        comm_poc::log_info("SCHED_FIFO priority set to " + std::to_string(priority));
    }
}

}  // namespace

int main(int argc, char** argv) {
    comm_poc::Config cfg;
    try {
        cfg = comm_poc::parse_cli(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << "chain_poc: " << e.what() << '\n';
        std::cerr << "Try '" << (argc > 0 ? argv[0] : "chain_poc") << " --help'.\n";
        return 2;
    }
    if (cfg.help) {
        comm_poc::print_usage(argc > 0 ? argv[0] : "chain_poc");
        return 0;
    }
    if (cfg.chain_role < 1 || cfg.chain_role > comm_poc::kMaxNodes) {
        std::cerr << "chain_poc: --chain-role 1.." << static_cast<int>(comm_poc::kMaxNodes)
                  << " is required\n";
        return 2;
    }
    if (!cfg.node_count_set) {
        cfg.node_count = 3;
    }
    if (cfg.node_count != 3) {
        std::cerr << "chain_poc: this stand requires three roles"
                  << '\n';
        return 2;
    }
    if (cfg.chain_role > cfg.node_count) {
        std::cerr << "chain_poc: --chain-role must be <= --node-count\n";
        return 2;
    }
    if (cfg.crash_test) {
        comm_poc::log_warn("--crash-test: intentional crash for gdb/core demo");
        comm_poc::crash_for_demo();
    }

    // Coordinator is 1, responders are 2..N. The generic socket's node_id is
    // only used for the old N x N accounting and maps to 0..N-1.
    cfg.node_id = static_cast<uint8_t>(cfg.chain_role - 1);
    cfg.role = comm_poc::Role::Node;

    comm_poc::set_log_quiet(cfg.quiet);
    install_signal_handlers();
    if (cfg.cpu >= 0) {
        pin_to_cpu(cfg.cpu);
    }
    if (cfg.rt_priority > 0) {
        request_realtime(cfg.rt_priority);
    }

    try {
        comm_poc::RawSocket transport(cfg);
        transport.open();
        comm_poc::ChainRunner runner(cfg, transport);
        return runner.run();
    } catch (const std::exception& e) {
        comm_poc::log_error(std::string("fatal: ") + e.what());
        return 1;
    }
}
