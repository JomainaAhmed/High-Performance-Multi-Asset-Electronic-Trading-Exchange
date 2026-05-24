#pragma once
#include <string>
#include <map>

namespace orderentry {

struct Holding {
    std::string symbol;
    int64_t quantity = 0;              // Positive for Long, Negative for Short
    double average_price = 0.0;        // Average entry price
    double realized_pnl = 0.0;         // Cumulative realized gains/losses
};

struct TradeRecord {
    uint64_t trade_id;
    std::string symbol;
    uint32_t quantity;
    double price;
    std::string buyer;
    std::string seller;
    std::string timestamp;
};

class Trader {
public:
    std::string id;
    std::string name;
    double cash_balance = 0.0;
    std::map<std::string, Holding> portfolio;

    Trader() = default;
    Trader(const std::string& trader_id, const std::string& trader_name, double initial_cash)
        : id(trader_id), name(trader_name), cash_balance(initial_cash) {}
};

} // namespace orderentry
