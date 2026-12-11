#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct Budget {
    uint64_t ns;
    const char* label;
};

struct Histogram {
    explicit Histogram(Budget limit) : budget(limit) {}

    Budget budget;
    uint64_t bin_width = 1;
    uint64_t upper_ns = 1;
    uint64_t total = 0;
    uint64_t over_budget = 0;
    uint64_t min_ns = 0;
    uint64_t max_ns = 0;
    std::vector<uint64_t> counts;

    void add(uint64_t value) {
        if (total == 0 || value < min_ns) min_ns = value;
        if (value > max_ns) max_ns = value;
        ++total;
        if (value > budget.ns) ++over_budget;
    }

    void build(uint64_t width, uint64_t bins) {
        bin_width = width == 0 ? 1 : width;
        upper_ns = bin_width * bins;
        counts.assign(static_cast<std::size_t>(bins), 0);
    }

    void count(uint64_t value) {
        std::size_t index = static_cast<std::size_t>(value / bin_width);
        if (index >= counts.size()) index = counts.size() - 1;
        ++counts[index];
    }
};

std::string xml_escape(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    for (char c : input) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default: out += c;
        }
    }
    return out;
}

std::string node_name(unsigned node, const char* suffix) {
    std::ostringstream out;
    out << "timing_hist_node" << std::setfill('0') << std::setw(2) << node << suffix;
    return out.str();
}

void write_csv(const std::filesystem::path& path, const Histogram& hist) {
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    if (!out) {
        throw std::runtime_error("cannot write " + path.string());
    }
    out << "bin_start_ns,bin_end_ns,count\n";
    for (std::size_t i = 0; i < hist.counts.size(); ++i) {
        out << (static_cast<uint64_t>(i) * hist.bin_width) << ','
            << (static_cast<uint64_t>(i + 1) * hist.bin_width) << ','
            << hist.counts[i] << '\n';
    }
}

void write_svg(const std::filesystem::path& path, const std::string& title,
               const Histogram& hist) {
    const int width = 960;
    const int height = 540;
    const int left = 72;
    const int right = 24;
    const int top = 48;
    const int bottom = 72;
    const int plot_w = width - left - right;
    const int plot_h = height - top - bottom;
    uint64_t ymax = 1;
    for (uint64_t count : hist.counts) {
        if (count > ymax) ymax = count;
    }

    std::ostringstream svg;
    svg << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << width
        << "\" height=\"" << height << "\" viewBox=\"0 0 " << width << ' ' << height
        << "\">\n"
        << "<rect width=\"100%\" height=\"100%\" fill=\"#ffffff\"/>\n"
        << "<text x=\"" << (width / 2) << "\" y=\"26\" text-anchor=\"middle\" "
        << "font-family=\"sans-serif\" font-size=\"16\" fill=\"#111\">"
        << xml_escape(title) << "</text>\n";
    svg << "<text x=\"12\" y=\"" << (top + plot_h / 2)
        << "\" text-anchor=\"middle\" transform=\"rotate(-90 12 " << (top + plot_h / 2)
        << ")\" font-family=\"sans-serif\" font-size=\"12\" fill=\"#333\">"
        << "iterations per bin</text>\n";
    svg << "<text x=\"" << (left + plot_w / 2) << "\" y=\"" << (height - 18)
        << "\" text-anchor=\"middle\" font-family=\"sans-serif\" font-size=\"12\" "
        << "fill=\"#333\">cycle duration, ns</text>\n";

    svg << "<line x1=\"" << left << "\" y1=\"" << (top + plot_h) << "\" x2=\""
        << (left + plot_w) << "\" y2=\"" << (top + plot_h)
        << "\" stroke=\"#222\" stroke-width=\"1\"/>\n";
    svg << "<line x1=\"" << left << "\" y1=\"" << top << "\" x2=\"" << left
        << "\" y2=\"" << (top + plot_h)
        << "\" stroke=\"#222\" stroke-width=\"1\"/>\n";

    for (int t = 1; t <= 5; ++t) {
        const int y = top + plot_h - (plot_h * t / 5);
        const uint64_t value = ymax * static_cast<uint64_t>(t) / 5;
        svg << "<line x1=\"" << left << "\" y1=\"" << y << "\" x2=\"" << (left + plot_w)
            << "\" y2=\"" << y << "\" stroke=\"#e5e5e5\" stroke-width=\"1\"/>\n";
        svg << "<text x=\"" << (left - 8) << "\" y=\"" << (y + 4)
            << "\" text-anchor=\"end\" font-family=\"sans-serif\" font-size=\"10\" "
            << "fill=\"#555\">" << value << "</text>\n";
    }

    const int xticks = 5;
    for (int t = 0; t <= xticks; ++t) {
        const int x = left + plot_w * t / xticks;
        const uint64_t value = hist.upper_ns * static_cast<uint64_t>(t) / xticks;
        svg << "<line x1=\"" << x << "\" y1=\"" << (top + plot_h) << "\" x2=\"" << x
            << "\" y2=\"" << (top + plot_h + 5)
            << "\" stroke=\"#222\" stroke-width=\"1\"/>\n";
        svg << "<text x=\"" << x << "\" y=\"" << (top + plot_h + 18)
            << "\" text-anchor=\"middle\" font-family=\"sans-serif\" font-size=\"10\" "
            << "fill=\"#555\">" << value << "</text>\n";
    }

    const double bar_width = static_cast<double>(plot_w) / static_cast<double>(hist.counts.size());
    for (std::size_t i = 0; i < hist.counts.size(); ++i) {
        const uint64_t count = hist.counts[i];
        if (count == 0) continue;
        const double h = static_cast<double>(plot_h) * static_cast<double>(count) /
                         static_cast<double>(ymax);
        const double x = left + static_cast<double>(i) * bar_width;
        const double y = top + plot_h - h;
        svg << "<rect x=\"" << std::fixed << std::setprecision(2) << (x + 0.5)
            << "\" y=\"" << y << "\" width=\"" << std::max(0.5, bar_width - 1.0)
            << "\" height=\"" << h
            << "\" fill=\"#3b7dd8\" stroke=\"#24558f\" stroke-width=\"0.3\"/>\n";
    }

    svg << "<text x=\"" << (left + plot_w) << "\" y=\"" << (top - 12)
        << "\" text-anchor=\"end\" font-family=\"sans-serif\" font-size=\"11\" "
        << "fill=\"#333\">n=" << hist.total << ", over " << hist.budget.label << "=" << hist.over_budget
        << ", min=" << hist.min_ns << " ns, max=" << hist.max_ns << " ns</text>\n";

    if (hist.upper_ns >= hist.budget.ns) {
        const double x = left + static_cast<double>(hist.budget.ns) /
                                  static_cast<double>(hist.upper_ns) * plot_w;
        svg << "<line x1=\"" << x << "\" y1=\"" << top << "\" x2=\"" << x << "\" y2=\""
            << (top + plot_h) << "\" stroke=\"#6a1b9a\" stroke-dasharray=\"4,3\" "
            << "stroke-width=\"1\"/>\n"
            << "<text x=\"" << (x + 4) << "\" y=\"" << (top + 12)
            << "\" font-family=\"sans-serif\" font-size=\"10\" fill=\"#6a1b9a\">"
            << "budget " << hist.budget.label << "</text>\n";
    } else {
        svg << "<text x=\"" << (left + plot_w) << "\" y=\"" << (top + plot_h - 8)
            << "\" text-anchor=\"end\" font-family=\"sans-serif\" font-size=\"10\" "
            << "fill=\"#6a1b9a\">" << hist.budget.label << " budget is outside this plot; over="
            << hist.over_budget << "</text>\n";
    }

    svg << "</svg>\n";
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    if (!out) {
        throw std::runtime_error("cannot write " + path.string());
    }
    out << svg.str();
}

}  // namespace

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    fs::path csv_path = "timing_all.csv";
    fs::path out_dir = "timing_plots";
    int bins = 100;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&](const char* what) -> std::string {
            if (i + 1 >= argc) {
                std::cerr << "histogram_gen: " << what << " requires a value\n";
                std::exit(2);
            }
            return argv[++i];
        };
        if (arg == "--csv") {
            csv_path = value("--csv");
        } else if (arg == "--out-dir") {
            out_dir = value("--out-dir");
        } else if (arg == "--bins") {
            bins = std::atoi(value("--bins").c_str());
        } else if (arg == "-h" || arg == "--help") {
            std::cout << "Usage: histogram_gen [--csv timing_all.csv] [--out-dir DIR] "
                         "[--bins N]\n"
                      << "Accepts both timing_all.csv and chain_poc chain_samples.csv.\n"
                      << "Writes timing_hist_nodeXX.svg/.csv and timing_hist_all.svg/.csv.\n";
            return 0;
        } else {
            std::cerr << "histogram_gen: unknown option " << arg << '\n';
            return 2;
        }
    }
    if (bins < 1 || bins > 10000) {
        std::cerr << "histogram_gen: --bins must be 1..10000\n";
        return 2;
    }

    std::ifstream in(csv_path);
    if (!in) {
        std::cerr << "histogram_gen: cannot open " << csv_path << '\n';
        return 1;
    }
    std::string line;
    if (!std::getline(in, line)) {
        std::cerr << "histogram_gen: empty CSV " << csv_path << '\n';
        return 1;
    }
    const bool chain_csv =
        line == "cycle_id,duration_ns,duration_us,partials_seen,result_valid,over_200us";
    const bool timing_csv =
        line == "node_id,iteration,duration_ns,recv_count,lost";
    if (!chain_csv && !timing_csv) {
        std::cerr << "histogram_gen: unexpected CSV header in " << csv_path << '\n';
        return 1;
    }

    std::map<unsigned, std::vector<uint64_t>> samples;
    uint64_t global_max = 0;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        unsigned node = 0;
        unsigned long long iteration = 0;
        unsigned long long duration = 0;
        int recv_count = 0;
        int lost = 0;
        if (chain_csv) {
            // chain_poc sampled CSV:
            // cycle_id,duration_ns,duration_us,partials_seen,result_valid,over_200us
            if (std::sscanf(line.c_str(), "%llu,%llu", &iteration, &duration) != 2) {
                std::cerr << "histogram_gen: bad chain CSV row: " << line << '\n';
                return 1;
            }
            node = 1;
            recv_count = 1;
            lost = 0;
        } else {
            if (std::sscanf(line.c_str(), "%u,%llu,%llu,%d,%d", &node, &iteration, &duration,
                            &recv_count, &lost) != 5) {
                std::cerr << "histogram_gen: bad CSV row: " << line << '\n';
                return 1;
            }
        }
        (void)iteration;
        (void)recv_count;
        (void)lost;
        samples[node].push_back(static_cast<uint64_t>(duration));
        if (duration > global_max) global_max = static_cast<uint64_t>(duration);
    }
    if (samples.empty()) {
        std::cerr << "histogram_gen: no data in " << csv_path << '\n';
        return 1;
    }
    if (global_max == 0) {
        global_max = 1;
    }
    const uint64_t bin_width = global_max / static_cast<uint64_t>(bins) + 1;
    const uint64_t upper = bin_width * static_cast<uint64_t>(bins);

    std::error_code ec;
    fs::create_directories(out_dir, ec);
    if (ec) {
        std::cerr << "histogram_gen: cannot create " << out_dir << ": " << ec.message() << '\n';
        return 1;
    }

    const Budget budget = chain_csv ? Budget{200000ULL, "200 us"} : Budget{200000000ULL, "200 ms"};
    Histogram all{budget};
    all.build(bin_width, static_cast<uint64_t>(bins));
    for (const auto& entry : samples) {
        Histogram hist{budget};
        hist.build(bin_width, static_cast<uint64_t>(bins));
        for (uint64_t value : entry.second) {
            hist.add(value);
            hist.count(value);
            all.add(value);
            all.count(value);
        }
        const std::string title = "Node " + std::to_string(entry.first) + ": n=" +
                                  std::to_string(hist.total) + ", over " + budget.label + "=" +
                                  std::to_string(hist.over_budget);
        write_svg(out_dir / node_name(entry.first, ".svg"), title, hist);
        write_csv(out_dir / node_name(entry.first, ".csv"), hist);
        std::cout << "histogram_gen: node " << entry.first << " -> "
                  << (out_dir / node_name(entry.first, ".svg")).string() << '\n';
    }

    const std::string all_title = (chain_csv ? "Full cycle (PC1): n=" : "All nodes: n=") + std::to_string(all.total) +
                                  ", over " + budget.label + "=" + std::to_string(all.over_budget);
    write_svg(out_dir / "timing_hist_all.svg", all_title, all);
    write_csv(out_dir / "timing_hist_all.csv", all);
    std::cout << "histogram_gen: all -> " << (out_dir / "timing_hist_all.svg").string()
              << '\n'
              << "histogram_gen: bins=" << bins << " width=" << bin_width
              << " ns upper=" << upper << " ns\n";
    return 0;
}
