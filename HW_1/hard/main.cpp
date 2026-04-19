// HW1 – Hard Task
// Multi-threaded merge of ~20 Databento MBO NDJSON files.
// Timestamps are ISO 8601 strings. price may be null. order_id is quoted.

#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <queue>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <algorithm>
#include <iomanip>
#include <stdexcept>
#include <dirent.h>
#include <nlohmann/json.hpp>
#include "MarketDataEvent.hpp"

using json     = nlohmann::json;
using EventVec = std::vector<MarketDataEvent>;
using Clock    = std::chrono::steady_clock;

static double elapsed(Clock::time_point t0) {
    return std::chrono::duration<double>(Clock::now() - t0).count();
}

static std::vector<std::string> getJsonFiles(const std::string& dir_path) {
    std::vector<std::string> paths;
    DIR* dir = opendir(dir_path.c_str());
    if (!dir) throw std::runtime_error("Cannot open directory: " + dir_path);
    struct dirent* entry;
    while ((entry = readdir(dir)) != nullptr) {
        std::string name = entry->d_name;
        if (name.size() > 9 && name.substr(name.size() - 9) == ".mbo.json")
            paths.push_back(dir_path + "/" + name);
    }
    closedir(dir);
    std::sort(paths.begin(), paths.end());
    return paths;
}

static MarketDataEvent parseEvent(const json& j) {
    MarketDataEvent e;
    if (j.contains("ts_recv") && j["ts_recv"].is_string())
        e.ts_recv = parseIsoTimestampNs(j["ts_recv"].get<std::string>());
    if (j.contains("hd") && j["hd"].is_object()) {
        const auto& hd = j["hd"];
        if (hd.contains("ts_event") && hd["ts_event"].is_string())
            e.ts_event = parseIsoTimestampNs(hd["ts_event"].get<std::string>());
        if (hd.contains("instrument_id") && hd["instrument_id"].is_number())
            e.instrument_id = hd["instrument_id"].get<uint32_t>();
    }
    if (j.contains("action") && j["action"].is_string()) { auto s=j["action"].get<std::string>(); e.action=s.empty()?'?':s[0]; }
    if (j.contains("side")   && j["side"].is_string())   { auto s=j["side"].get<std::string>();   e.side  =s.empty()?'?':s[0]; }
    if (j.contains("price")  && !j["price"].is_null() && j["price"].is_number())
        e.price_raw = j["price"].get<int64_t>();
    if (j.contains("size")   && j["size"].is_number())   e.size = j["size"].get<uint32_t>();
    if (j.contains("order_id")) {
        if      (j["order_id"].is_string()) e.order_id = std::stoull(j["order_id"].get<std::string>());
        else if (j["order_id"].is_number()) e.order_id = j["order_id"].get<uint64_t>();
    }
    if (j.contains("flags")    && j["flags"].is_number())    e.flags    = j["flags"].get<uint8_t>();
    if (j.contains("sequence") && j["sequence"].is_number()) e.sequence = j["sequence"].get<uint32_t>();
    return e;
}

static EventVec readFile(const std::string& path) {
    EventVec events;
    std::ifstream f(path);
    if (!f.is_open()) { std::cerr << "[warn] Cannot open: " << path << "\n"; return events; }
    std::string line;
    while (std::getline(f, line)) {
        if (line.empty() || line.front() != '{') continue;
        try {
            MarketDataEvent e = parseEvent(json::parse(line));
            if (e.isValidTimestamp()) events.push_back(e);
        } catch (...) {}
    }
    return events;
}

struct HeapEntry {
    uint64_t ts; size_t fi, ei;
    bool operator>(const HeapEntry& o) const { return ts > o.ts; }
};

static EventVec flatMerge(const std::vector<EventVec>& streams) {
    size_t total = 0; for (auto& s : streams) total += s.size();
    EventVec merged; merged.reserve(total);
    std::priority_queue<HeapEntry, std::vector<HeapEntry>, std::greater<HeapEntry>> pq;
    for (size_t i = 0; i < streams.size(); ++i)
        if (!streams[i].empty()) pq.push({streams[i][0].ts_recv, i, 0});
    while (!pq.empty()) {
        auto [ts, fi, ei] = pq.top(); pq.pop();
        merged.push_back(streams[fi][ei]);
        if (ei + 1 < streams[fi].size()) pq.push({streams[fi][ei+1].ts_recv, fi, ei+1});
    }
    return merged;
}

static EventVec mergePair(const EventVec& a, const EventVec& b) {
    EventVec out; out.reserve(a.size() + b.size());
    std::merge(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(out),
               [](const MarketDataEvent& x, const MarketDataEvent& y){ return x.ts_recv < y.ts_recv; });
    return out;
}
static EventVec hierarchyMergeImpl(std::vector<EventVec>& s, size_t lo, size_t hi) {
    if (lo == hi)     return std::move(s[lo]);
    if (lo+1 == hi)   return mergePair(s[lo], s[hi]);
    size_t mid = (lo+hi)/2;
    auto L = hierarchyMergeImpl(s, lo, mid);
    auto R = hierarchyMergeImpl(s, mid+1, hi);
    return mergePair(L, R);
}
static EventVec hierarchyMerge(std::vector<EventVec> s) {
    if (s.empty()) return {};
    return hierarchyMergeImpl(s, 0, s.size()-1);
}

class DispatchQueue {
    std::mutex mtx_; std::condition_variable cv_;
    std::queue<MarketDataEvent> q_; bool done_ = false;
public:
    void push(MarketDataEvent e) { { std::lock_guard<std::mutex> lk(mtx_); q_.push(std::move(e)); } cv_.notify_one(); }
    void finish()                { { std::lock_guard<std::mutex> lk(mtx_); done_ = true; }          cv_.notify_all(); }
    bool pop(MarketDataEvent& out) {
        std::unique_lock<std::mutex> lk(mtx_);
        cv_.wait(lk, [&]{ return !q_.empty() || done_; });
        if (q_.empty()) return false;
        out = std::move(q_.front()); q_.pop(); return true;
    }
};

static uint64_t dispatchAll(DispatchQueue& dq, bool print) {
    uint64_t count = 0; MarketDataEvent e;
    while (dq.pop(e)) { if (print) processMarketDataEvent(e); ++count; }
    return count;
}

struct BenchResult { std::string label; double parse_sec=0, merge_sec=0, dispatch_sec=0; uint64_t total=0; };

static void runStrategy(const std::string& label, const std::vector<EventVec>& streams,
                        double parse_sec, bool print_events, bool use_flat, BenchResult& res) {
    res.label = label; res.parse_sec = parse_sec;
    auto t0 = Clock::now();
    EventVec merged;
    if (use_flat) { merged = flatMerge(streams); }
    else { std::vector<EventVec> copies = streams; merged = hierarchyMerge(std::move(copies)); }
    res.merge_sec = elapsed(t0);
    DispatchQueue dq;
    auto t1 = Clock::now();
    std::thread dispatcher([&]{ res.total = dispatchAll(dq, print_events); });
    for (auto& e : merged) dq.push(e);
    dq.finish(); dispatcher.join();
    res.dispatch_sec = elapsed(t1);
}

static void printResult(const BenchResult& r) {
    double total = r.parse_sec + r.merge_sec + r.dispatch_sec;
    double tp = total > 0 ? r.total / total : 0;
    std::cout << "\n┌─ " << r.label << "\n"
              << std::fixed << std::setprecision(4)
              << "│  Parse (parallel)  : " << r.parse_sec    << " s\n"
              << "│  Merge             : " << r.merge_sec    << " s\n"
              << "│  Dispatch          : " << r.dispatch_sec << " s\n"
              << "│  Total wall-clock  : " << total          << " s\n"
              << "│  Messages          : " << r.total        << "\n"
              << std::fixed << std::setprecision(0)
              << "│  Throughput        : " << tp             << " msg/s\n"
              << "└─────────────────────────────────────────────────\n";
}

int main(int argc, char* argv[]) {
    if (argc < 2) { std::cerr << "Usage: " << argv[0] << " <folder> [--print]\n"; return 1; }
    const bool print_events = (argc >= 3 && std::string(argv[2]) == "--print");
    std::vector<std::string> paths;
    try { paths = getJsonFiles(argv[1]); }
    catch (const std::exception& ex) { std::cerr << "Error: " << ex.what() << "\n"; return 1; }
    if (paths.empty()) { std::cerr << "No .mbo.json files found in: " << argv[1] << "\n"; return 1; }
    std::cout << "Found " << paths.size() << " .mbo.json file(s)\n";
    std::cout << "Parsing in parallel...\n";
    auto t_parse = Clock::now();
    std::vector<EventVec> streams(paths.size());
    {
        std::vector<std::thread> producers;
        for (size_t i = 0; i < paths.size(); ++i)
            producers.emplace_back([&,i]{ streams[i] = readFile(paths[i]); });
        for (auto& t : producers) t.join();
    }
    double parse_sec = elapsed(t_parse);
    size_t total_parsed = 0; for (auto& s : streams) total_parsed += s.size();
    std::cout << "Parsed " << total_parsed << " events in "
              << std::fixed << std::setprecision(3) << parse_sec << " s\n";
    BenchResult flat_res, hier_res;
    runStrategy("Flat Merger    (k-way, single min-heap)",      streams, parse_sec, print_events, true,  flat_res);
    runStrategy("Hierarchy Merger (recursive binary tree)",     streams, parse_sec, print_events, false, hier_res);
    std::cout << "\n========= BENCHMARK RESULTS =========";
    printResult(flat_res);
    printResult(hier_res);
    std::cout << "\nMerge winner: ";
    if (flat_res.merge_sec <= hier_res.merge_sec)
        std::cout << "Flat (" << std::fixed << std::setprecision(1) << hier_res.merge_sec/flat_res.merge_sec << "x faster)\n";
    else
        std::cout << "Hierarchy (" << std::fixed << std::setprecision(1) << flat_res.merge_sec/hier_res.merge_sec << "x faster)\n";
    return 0;
}