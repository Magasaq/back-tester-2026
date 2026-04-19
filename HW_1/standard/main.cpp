// HW1 – Standard Task
// Reads one Databento MBO NDJSON file. Timestamps are ISO 8601 strings.
// price may be null. order_id is a quoted string.

#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "MarketDataEvent.hpp"

using json = nlohmann::json;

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

    if (j.contains("action") && j["action"].is_string()) { auto s = j["action"].get<std::string>(); e.action = s.empty() ? '?' : s[0]; }
    if (j.contains("side")   && j["side"].is_string())   { auto s = j["side"].get<std::string>();   e.side   = s.empty() ? '?' : s[0]; }

    if (j.contains("price") && !j["price"].is_null() && j["price"].is_number())
        e.price_raw = j["price"].get<int64_t>();

    if (j.contains("size") && j["size"].is_number())
        e.size = j["size"].get<uint32_t>();

    if (j.contains("order_id")) {
        if (j["order_id"].is_string())
            e.order_id = std::stoull(j["order_id"].get<std::string>());
        else if (j["order_id"].is_number())
            e.order_id = j["order_id"].get<uint64_t>();
    }

    if (j.contains("flags")    && j["flags"].is_number())    e.flags    = j["flags"].get<uint8_t>();
    if (j.contains("sequence") && j["sequence"].is_number()) e.sequence = j["sequence"].get<uint32_t>();

    return e;
}

int main(int argc, char* argv[]) {
    if (argc != 2) { std::cerr << "Usage: " << argv[0] << " <file.mbo.json>\n"; return 1; }

    std::ifstream file(argv[1]);
    if (!file.is_open()) { std::cerr << "Cannot open: " << argv[1] << "\n"; return 1; }

    std::vector<MarketDataEvent> events;
    events.reserve(2'000'000);

    std::string line;
    size_t lines_read = 0, parse_errors = 0, undef_skip = 0;

    while (std::getline(file, line)) {
        ++lines_read;
        if (line.empty() || line.front() != '{') continue;
        try {
            auto j = json::parse(line);
            MarketDataEvent e = parseEvent(j);
            if (!e.isValidTimestamp()) { ++undef_skip; continue; }
            events.push_back(e);
        } catch (...) { ++parse_errors; }
    }

    const size_t N = events.size();

    std::cout << "=== First " << std::min(N, size_t{10}) << " Events ===\n";
    for (size_t i = 0; i < std::min(N, size_t{10}); ++i)
        processMarketDataEvent(events[i]);

    std::cout << "\n=== Last " << std::min(N, size_t{10}) << " Events ===\n";
    size_t from = N > 10 ? N - 10 : 0;
    for (size_t i = from; i < N; ++i)
        processMarketDataEvent(events[i]);

    std::cout << "\n=== Summary ===\n";
    std::cout << "Lines read              : " << lines_read   << "\n";
    std::cout << "Messages processed      : " << N            << "\n";
    std::cout << "Skipped (undef ts)      : " << undef_skip   << "\n";
    std::cout << "Parse errors            : " << parse_errors << "\n";
    if (!events.empty()) {
        auto printTs = [](uint64_t ns) {
            time_t t = (time_t)(ns / 1'000'000'000ULL);
            char buf[32]; struct tm* tm = gmtime(&t);
            strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", tm);
            std::cout << buf << "." << std::setfill('0') << std::setw(9)
                      << (ns % 1'000'000'000ULL) << "Z" << std::setfill(' ');
        };
        std::cout << "First ts_recv           : "; printTs(events.front().ts_recv); std::cout << "\n";
        std::cout << "Last  ts_recv           : "; printTs(events.back().ts_recv);  std::cout << "\n";
    }
    return 0;
}