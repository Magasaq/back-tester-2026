#pragma once
#include <cstdint>
#include <iostream>
#include <iomanip>
#include <string>
#include <ctime>

static constexpr uint64_t UNDEF_TIMESTAMP = 18446744073709551615ULL;
static constexpr int64_t  UNDEF_PRICE     = 9223372036854775807LL;

// ---------------------------------------------------------------------------
// parseIsoTimestampNs
//   Converts "2026-03-09T07:52:41.368148840Z" → nanoseconds since epoch.
//   The fractional seconds part can be up to 9 digits (nanoseconds).
// ---------------------------------------------------------------------------
inline uint64_t parseIsoTimestampNs(const std::string& s) {
    if (s.empty()) return UNDEF_TIMESTAMP;
    struct tm tm = {};
    const char* p = s.c_str();
    int yr, mo, dy, hr, mn, sc;
    if (sscanf(p, "%4d-%2d-%2dT%2d:%2d:%2d", &yr, &mo, &dy, &hr, &mn, &sc) != 6)
        return UNDEF_TIMESTAMP;
    tm.tm_year = yr - 1900;
    tm.tm_mon  = mo - 1;
    tm.tm_mday = dy;
    tm.tm_hour = hr;
    tm.tm_min  = mn;
    tm.tm_sec  = sc;
    tm.tm_isdst = 0;
#ifdef _WIN32
    time_t epoch = _mkgmtime(&tm);
#else
    time_t epoch = timegm(&tm);
#endif
    if (epoch == (time_t)-1) return UNDEF_TIMESTAMP;
    uint64_t ns = static_cast<uint64_t>(epoch) * 1'000'000'000ULL;
    const char* dot = strchr(p + 19, '.');
    if (dot) {
        ++dot;
        uint64_t frac = 0;
        int digits = 0;
        while (*dot >= '0' && *dot <= '9' && digits < 9) {
            frac = frac * 10 + (*dot - '0');
            ++dot; ++digits;
        }
        while (digits++ < 9) frac *= 10;
        ns += frac;
    }
    return ns;
}

struct MarketDataEvent {
    uint64_t ts_recv       = 0;
    uint64_t ts_event      = 0;
    uint64_t order_id      = 0;
    int64_t  price_raw     = UNDEF_PRICE;
    uint32_t size          = 0;
    uint32_t instrument_id = 0;
    uint32_t sequence      = 0;
    uint8_t  flags         = 0;
    char     side          = '?';
    char     action        = '?';

    double price() const { return price_raw * 1e-9; }
    bool isValidPrice()     const { return price_raw != UNDEF_PRICE; }
    bool isValidTimestamp() const { return ts_recv != UNDEF_TIMESTAMP && ts_recv > 0; }
    bool operator>(const MarketDataEvent& o) const { return ts_recv > o.ts_recv; }
};

inline void processMarketDataEvent(const MarketDataEvent& e) {
    uint64_t sec = e.ts_recv / 1'000'000'000ULL;
    uint64_t ns  = e.ts_recv % 1'000'000'000ULL;
    time_t t = (time_t)sec;
    struct tm* tm = gmtime(&t);
    char buf[32];
    strftime(buf, sizeof(buf), "%H:%M:%S", tm);
    std::cout << "ts=" << buf << "." << std::setfill('0') << std::setw(9) << ns
              << std::setfill(' ')
              << "  id="    << e.order_id
              << "  instr=" << e.instrument_id
              << "  side="  << e.side
              << "  px=";
    if (e.isValidPrice())
        std::cout << std::fixed << std::setprecision(6) << e.price();
    else
        std::cout << "null";
    std::cout << "  sz=" << e.size << "  act=" << e.action << "\n";
}