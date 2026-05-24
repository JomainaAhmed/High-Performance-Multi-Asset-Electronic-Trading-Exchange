// Copyright (c) 2017 Object Computing, Inc.
// All rights reserved.
// See the file license.txt for licensing information.
#include "Market.h"
#include "Util.h"

#include <functional> 
#include <cctype>
#include <locale>
#include <iomanip>
#include <chrono>
#include <fstream>
#include <sstream>

namespace {
    ///////////////////////
    // depth display helper
    void displayDepthLevel(std::ostream & out, const liquibook::book::DepthLevel & level)
    {
        out << "\tPrice "  <<  level.price();
        out << " Count: " << level.order_count();
        out << " Quantity: " << level.aggregate_qty();
        if(level.is_excess())
        {
            out << " EXCESS";
        }
        out << " Change id#: " << level.last_change();
        out << std::endl;
    }

    void publishDepth(std::ostream & out, const orderentry::BookDepth & depth)
    {
        liquibook::book::ChangeId published = depth.last_published_change();
        bool needTitle = true;
        // Iterate awkwardly
        auto pos = depth.bids();
        auto back = depth.last_bid_level();
        bool more = true;
        while(more)
        {
            if(pos->aggregate_qty() !=0 && pos->last_change() > published)
            {
                if(needTitle)
                {
                    out << "\n\tBIDS:\n";
                    needTitle = false;
                }
                displayDepthLevel(out, *pos);
            }
            ++pos;
            more = pos != back;
        }

        needTitle = true;
        pos = depth.asks();
        back = depth.last_ask_level();
        more = true;
        while(more)
        {
            if(pos->aggregate_qty() !=0 && pos->last_change() > published)
            {
                if(needTitle)
                {
                    out << "\n\tASKS:\n";
                    needTitle = false;
                }
                displayDepthLevel(out, *pos);
            }
            ++pos;
            more = pos != back;
        }
    }
}

namespace orderentry
{

uint32_t Market::orderIdSeed_ = 0;

Market::Market(std::ostream * out)
: logFile_(out)
{
    loadState();
}

Market::~Market()
{
}

const char * 
Market::prompt()
{
    return "\t(B)uy\n\t(S)ell\n\t(M)odify\n\t(C)ancel\n\t(D)isplay\n";
}

void 
Market::help(std::ostream & out)
{
    out << "Commands:\n"
        << "Buy/Sell: Create a new Limit or Stop order and add it to the book\n"
        << "  Arguments for BUY or SELL\n"
        << "     <Quantity> <Symbol> <Price>  (or symbol-first format: <Symbol> <Quantity> [@ <Price>])\n"
        << "     AON            (optional)\n"
        << "     IOC            (optional)\n"
        << "     STOP <Price>   (optional)\n"
        << "     TRADER <ID>    (optional)\n"
        << "     ;              end of order\n"
        << std::endl;

    out << "Buy_Market/Sell_Market: Create a new Market order (price = 0)\n"
        << "  Arguments:\n"
        << "     <Symbol> <Quantity> [TRADER <ID>]\n"
        << std::endl;

    out << "Buy_Stop/Sell_Stop: Create a new Stop Market trigger order\n"
        << "  Arguments:\n"
        << "     <Symbol> <Quantity> <StopPrice> [TRADER <ID>]\n"
        << std::endl;

    out << "Modify_Order: Request Modify an existing order\n"
        << "  Arguments:\n"
        << "     <order#> PRICE <new price> QUANTITY <change>\n"
        << std::endl;

    out << "Cancel_Order: Request cancel an existing order\n"
        << "  Arguments:\n"
        << "     <order#>\n"
        << std::endl;

    out << "Display: Display status of an existing order\n"
        << "  Arguments:\n"
        << "     +       (enable verbose display)\n"
        << "     <order#> or <symbol> or \"all\"\n"
        << std::endl;

    out << "Create_Trader: Create a new trader account\n"
        << "  Arguments:\n"
        << "     <TraderID> <Name> <InitialCash>\n"
        << std::endl;

    out << "Deposit_Funds: Deposit cash into a trader's account\n"
        << "  Arguments:\n"
        << "     <TraderID> <Amount>\n"
        << std::endl;

    out << "View_Account: View detailed statistics of a trader account\n"
        << "  Arguments:\n"
        << "     <TraderID>\n"
        << std::endl;

    out << "Trade History Commands:\n"
        << "  VIEW_TRADE_HISTORY (VTH)            - Displays complete trade logs\n"
        << "  VIEW_SYMBOL_HISTORY (VSH) <Symbol>  - Displays trade logs for a specific asset\n"
        << "  EXPORT_TRADES_CSV (ET) [Filename]   - Exports trade database to CSV\n"
        << std::endl;

    out << "Market Analytics Commands:\n"
        << "  VIEW_MARKET_STATS (VMS)             - Displays global trading telemetry\n"
        << "  VIEW_SYMBOL_STATS (VSS) <Symbol>    - Displays asset-specific stats (VWAP, High, Low, etc.)\n"
        << "  EXPORT_ANALYTICS (EA) [Filename]    - Exports statistics report to CSV\n"
        << std::endl;

    out << "Benchmark Suite:\n"
        << "  RUN_BENCHMARK (RB)                  - Runs engine latency and throughput bench\n"
        << std::endl;
}

bool 
Market::apply(const std::vector<std::string> & tokens)
{
    const std::string & command = tokens[0];
    if(command == "BUY" || command == "B")
    {
        return doAdd("BUY", tokens, 1);
    }
    if(command == "SELL" || command == "S")
    {
        return doAdd("SELL", tokens, 1);
    }
    else if(command == "BUY_MARKET" || command == "BM")
    {
        if (tokens.size() < 3) {
            out() << "--Error: BUY_MARKET requires <Symbol> <Quantity>" << std::endl;
            return false;
        }
        std::vector<std::string> newTokens;
        newTokens.push_back("BUY");
        newTokens.push_back(tokens[1]); // Symbol
        newTokens.push_back(tokens[2]); // Quantity
        newTokens.push_back("MARKET");  // Price is MARKET
        for (size_t i = 3; i < tokens.size(); ++i) {
            newTokens.push_back(tokens[i]);
        }
        return doAdd("BUY", newTokens, 1);
    }
    else if(command == "SELL_MARKET" || command == "SM")
    {
        if (tokens.size() < 3) {
            out() << "--Error: SELL_MARKET requires <Symbol> <Quantity>" << std::endl;
            return false;
        }
        std::vector<std::string> newTokens;
        newTokens.push_back("SELL");
        newTokens.push_back(tokens[1]); // Symbol
        newTokens.push_back(tokens[2]); // Quantity
        newTokens.push_back("MARKET");  // Price is MARKET
        for (size_t i = 3; i < tokens.size(); ++i) {
            newTokens.push_back(tokens[i]);
        }
        return doAdd("SELL", newTokens, 1);
    }
    else if(command == "BUY_STOP" || command == "BS")
    {
        if (tokens.size() < 4) {
            out() << "--Error: BUY_STOP requires <Symbol> <Quantity> <StopPrice>" << std::endl;
            return false;
        }
        std::vector<std::string> newTokens;
        newTokens.push_back("BUY");
        newTokens.push_back(tokens[1]); // Symbol
        newTokens.push_back(tokens[2]); // Quantity
        newTokens.push_back("MARKET");  // Limit Price is MARKET
        newTokens.push_back("STOP");
        newTokens.push_back(tokens[3]); // Stop Price
        for (size_t i = 4; i < tokens.size(); ++i) {
            newTokens.push_back(tokens[i]);
        }
        return doAdd("BUY", newTokens, 1);
    }
    else if(command == "SELL_STOP" || command == "SS")
    {
        if (tokens.size() < 4) {
            out() << "--Error: SELL_STOP requires <Symbol> <Quantity> <StopPrice>" << std::endl;
            return false;
        }
        std::vector<std::string> newTokens;
        newTokens.push_back("SELL");
        newTokens.push_back(tokens[1]); // Symbol
        newTokens.push_back(tokens[2]); // Quantity
        newTokens.push_back("MARKET");  // Limit Price is MARKET
        newTokens.push_back("STOP");
        newTokens.push_back(tokens[3]); // Stop Price
        for (size_t i = 4; i < tokens.size(); ++i) {
            newTokens.push_back(tokens[i]);
        }
        return doAdd("SELL", newTokens, 1);
    }
    else if (command == "CANCEL" || command == "C" || command == "CANCEL_ORDER" || command == "CO")
    {
        return doCancel(tokens, 1);
    }
    else if(command == "MODIFY" || command == "M" || command == "MODIFY_ORDER" || command == "MO")
    {
        return doModify(tokens, 1);
    }
    else if(command == "DISPLAY" || command == "D")
    {
        return doDisplay(tokens, 1);
    }
    else if(command == "CREATE_TRADER" || command == "CT")
    {
        return doCreateTrader(tokens, 1);
    }
    else if(command == "DEPOSIT_FUNDS" || command == "DF")
    {
        return doDepositFunds(tokens, 1);
    }
    else if(command == "VIEW_ACCOUNT" || command == "VA")
    {
        return doViewAccount(tokens, 1);
    }
    else if(command == "VIEW_TRADE_HISTORY" || command == "VTH")
    {
        return doViewTradeHistory(tokens, 1);
    }
    else if(command == "VIEW_SYMBOL_HISTORY" || command == "VSH")
    {
        return doViewSymbolHistory(tokens, 1);
    }
    else if(command == "EXPORT_TRADES_CSV" || command == "ET")
    {
        return doExportTradesCSV(tokens, 1);
    }
    else if(command == "VIEW_MARKET_STATS" || command == "VMS")
    {
        return doViewMarketStats(tokens, 1);
    }
    else if(command == "VIEW_SYMBOL_STATS" || command == "VSS")
    {
        return doViewSymbolStats(tokens, 1);
    }
    else if(command == "EXPORT_ANALYTICS" || command == "EA")
    {
        return doExportAnalytics(tokens, 1);
    }
    else if(command == "RUN_BENCHMARK" || command == "RB")
    {
        return doRunBenchmark(tokens, 1);
    }
    return false;
}


////////
// ADD
bool 
Market::doAdd(const  std::string & side, const std::vector<std::string> & tokens, size_t pos)
{
    liquibook::book::Quantity quantity = 0;
    std::string symbol = "";
    uint32_t price = 0;

    std::string firstToken = nextToken(tokens, pos);
    if (firstToken.empty())
    {
        quantity = promptForUint32("Quantity");
        symbol = promptForString("Symbol");
        price = promptForPrice("Limit Price or MKT");
    }
    else
    {
        // Check if firstToken is numeric or not
        bool isNumeric = true;
        for (char c : firstToken)
        {
            if (!std::isdigit(c)) { isNumeric = false; break; }
        }
        
        if (isNumeric)
        {
            // Standard syntax: BUY <Quantity> <Symbol> <Price>
            quantity = toUint32(firstToken);
            symbol = nextToken(tokens, pos);
            std::string priceStr = nextToken(tokens, pos);
            if (!priceStr.empty())
            {
                price = stringToPrice(priceStr);
            }
            else
            {
                price = promptForPrice("Limit Price or MKT");
            }
        }
        else
        {
            // Symbol-first syntax: BUY <Symbol> <Quantity> [@ <Price>]
            symbol = firstToken;
            std::string qtyStr = nextToken(tokens, pos);
            if (!qtyStr.empty())
            {
                quantity = toUint32(qtyStr);
            }
            else
            {
                quantity = promptForUint32("Quantity");
            }
            
            std::string next = nextToken(tokens, pos);
            if (next == "@")
            {
                next = nextToken(tokens, pos); // skip '@' and get the price
            }
            if (!next.empty())
            {
                price = stringToPrice(next);
            }
            else
            {
                price = promptForPrice("Limit Price or MKT");
            }
        }
    }

    // sanity check
    if(quantity == 0 || quantity > 1000000000)
    {
        out() << "--Expecting quantity" << std::endl;
        return false;
    }

    if(!symbolIsDefined(symbol))
    {
        if(symbol[0] == '+' || symbol[0] == '!')
        {
            bool useDepth = symbol[0] == '!';
            symbol = symbol.substr(1);
            if(!symbolIsDefined(symbol))
            {
                addBook(symbol, useDepth);
            }
        }
        else
        {
            std::string bookType;
            while(bookType != "S" 
              && bookType != "D" 
              && bookType != "N")
            {
              bookType = promptForString(
              "New Symbol " + symbol +  
              ". \nAdd [S]imple book, or [D]epth book, or 'N' to cancel request.\n[SDN}");
            }
            if(bookType == "N")
            {
                out() << "Request ignored" << std::endl;
                return false;
            }
            bool useDepth = bookType == "D";
            addBook(symbol, useDepth);
        }
    }

    if(price > 10000000)
    {
        out() << "--Expecting price or MARKET" << std::endl;
        return false;
    }

    //////////////////////////
    // OPTIONS: AON, IOC STOP TRADER
    bool aon = false;
    bool ioc = false;
    liquibook::book::Price stopPrice = 0;
    std::string traderId = "DEFAULT";
    bool go = false;
    while(!go)
    {
        bool prompted = false;
        bool optionOk = false;
        std::string option = nextToken(tokens, pos);
        if(option.empty())
        {
            prompted = true;
            option = promptForString("AON, or IOC, or STOP, or TRADER, or END");
        }
        if(option == ";" || option == "E" || option == "END")
        {
            go = true;
            optionOk = true;
        }
        else if(option == "A" || option == "AON")
        {
            aon = true;
            optionOk = true;
        }
        else if(option == "I" || option == "IOC")
        {
            ioc = true;
            optionOk = true;
        }
        else if(option == "S" || option == "STOP")
        {
            std::string stopstr = nextToken(tokens, pos);

            if(!stopstr.empty())
            {
                stopPrice = stringToPrice(stopstr);
            } 
            else
            {
                stopPrice = promptForUint32("Stop Price");
                prompted = true;
            }
            optionOk = stopPrice <= 10000000;
        }
        else if(option == "T" || option == "TRADER")
        {
            std::string tid = nextToken(tokens, pos);
            if(!tid.empty())
            {
                traderId = tid;
                optionOk = true;
            }
            else
            {
                traderId = promptForString("Trader ID");
                prompted = true;
                optionOk = !traderId.empty();
            }
        }
        if(!optionOk)
        {
            out() << "Unknown option " << option << std::endl;
            if(!prompted)
            {
                out() << "--Expecting AON IOC STOP TRADER or END" << std::endl;
                return false;
            }
        }
    }

    // Auto-create DEFAULT trader if it doesn't exist
    if (traders_.find(traderId) == traders_.end())
    {
        if (traderId == "DEFAULT")
        {
            traders_[traderId] = Trader(traderId, "Default Account", 1000000.0);
        }
        else
        {
            out() << "--Error: Trader ID " << traderId << " does not exist. Please create it first using CREATE_TRADER." << std::endl;
            Logger::log(Logger::ERROR, "Order rejected: Trader ID " + traderId + " does not exist.");
            return false;
        }
    }

    // Pre-Trade Risk Check
    auto traderIt = traders_.find(traderId);
    if (side == "BUY" && price > 0)
    {
        double requiredCash = (double)quantity * price;
        if (traderIt->second.cash_balance < requiredCash)
        {
            out() << "--Error: Trader " << traderId << " has insufficient cash balance ($" 
                  << std::fixed << std::setprecision(2) << traderIt->second.cash_balance 
                  << ") for required limit order of $" << requiredCash << std::endl;
            Logger::log(Logger::ERROR, "Order rejected: Trader " + traderId + " has insufficient cash balance ($" + std::to_string(traderIt->second.cash_balance) + ") for limit cost of $" + std::to_string(requiredCash));
            return false;
        }
    }

    std::string orderId = std::to_string(++orderIdSeed_);

    OrderPtr order = std::make_shared<Order>(orderId, side == "BUY", quantity, symbol, price, stopPrice, aon, ioc, traderId);

    const liquibook::book::OrderConditions AON(liquibook::book::oc_all_or_none);
    const liquibook::book::OrderConditions IOC(liquibook::book::oc_immediate_or_cancel);
    const liquibook::book::OrderConditions NOC(liquibook::book::oc_no_conditions);

    const liquibook::book::OrderConditions conditions = 
        (aon ? AON : NOC) | (ioc ? IOC : NOC);

    auto book = findBook(symbol);
    if(!book)
    {
        out() << "--No order book for symbol" << symbol << std::endl;
        Logger::log(Logger::ERROR, "Order rejected: No order book for symbol " + symbol);
        return false;
    }

    order->onSubmitted();
    out() << "ADDING order:  " << *order << " Trader: " << traderId << std::endl;
    Logger::log(Logger::INFO, "New order submitted: ID=" + orderId + ", Side=" + side + ", Symbol=" + symbol + ", Qty=" + std::to_string(quantity) + ", Price=" + std::to_string(price) + ", StopPrice=" + std::to_string(stopPrice) + ", Trader=" + traderId);

    orders_[orderId] = order;
    book->add(order, conditions);
    saveState();
    return true;
}

///////////
// CANCEL
bool
Market::doCancel(const std::vector<std::string> & tokens, size_t position)
{
    OrderPtr order;
    OrderBookPtr book;
    if(!findExistingOrder(tokens, position, order, book))
    {
        return false;
    }
    out() << "Requesting Cancel: " << *order << std::endl;
    book->cancel(order);
    return true;
}

///////////
// MODIFY
bool
Market::doModify(const std::vector<std::string> & tokens, size_t position)
{
    OrderPtr order;
    OrderBookPtr book;
    if(!findExistingOrder(tokens, position, order, book))
    {
        return false;
    }

    //////////////
    // options
    //////////////////////////
    // OPTIONS: PRICE (price) ; QUANTITY (delta)

    int64_t quantityChange = liquibook::book::SIZE_UNCHANGED;
    liquibook::book::Price price = liquibook::book::PRICE_UNCHANGED;

    bool go = false;
    while(!go)
    {
        bool prompted = false;
        bool optionOk = false;
        std::string option = nextToken(tokens, position);
        if(option.empty())
        {
            prompted = true;
            option = promptForString("PRICE, or QUANTITY, or END");
        }
        if(option == ";" || option == "E" || option == "END")
        {
            go = true;
            optionOk = true;
        }
        else if(option == "P" || option == "PRICE")
        {
            uint32_t newPrice = INVALID_UINT32;
            std::string priceStr = nextToken(tokens, position);
            if(priceStr.empty())
            {
                newPrice = promptForUint32("New Price");
            }
            else
            {
                newPrice = toUint32(priceStr);
            }

            if(newPrice > 0 && newPrice != INVALID_UINT32)
            {
                price = newPrice;
                optionOk = true;
            }
            else
            {
                out() << "Invalid price" << std::endl;
            }
        }
        else if(option == "Q" || option == "QUANTITY")
        {
            int32_t qty = INVALID_INT32;
            std::string qtyStr = nextToken(tokens, position);
            if(qtyStr.empty())
            {
                qty = promptForInt32("Change in quantity");
            }
            else
            {
                qty = toInt32(qtyStr);
            }
            if(qty != INVALID_INT32)
            {
                quantityChange = qty;
                optionOk = true;
            }
            else
            {
                out() << "Invalid quantity change." << std::endl;
            }
        }

        if(!optionOk)
        {
            out() << "Unknown or invalid option " << option << std::endl;
            if(!prompted)
            {
                out() << "--Expecting PRICE <price>, or QUANTITY <change>, or  END" << std::endl;
                return false;
            }
        }
    }

    book->replace(order, quantityChange, price);
    out() << "Requested Modify" ;
    if(quantityChange != liquibook::book::SIZE_UNCHANGED)
    {
        out() << " QUANTITY  += " << quantityChange;
    }
    if(price != liquibook::book::PRICE_UNCHANGED)
    {
        out() << " PRICE " << price;
    }
    out() << std::endl;
    return true;
}

///////////
// DISPLAY
bool
Market::doDisplay(const std::vector<std::string> & tokens, size_t pos)
{
    bool verbose = false;
    // see if first token could be an order id.
    // todo: handle prompted imput!
    std::string parameter = nextToken(tokens, pos);
    if(parameter.empty())
    {
        parameter = promptForString("+ or #OrderId or -orderOffset or symbol or \"ALL\"");
    }
    else
    {
        --pos; // Don't consume this parameter yet.
    }
    if(parameter[0] == '+')
    {
        verbose = true;
        if(parameter.length() > 1)
        {
            parameter = parameter.substr(1);
        }
        else
        {
            ++pos; // now we can consume the first parameter (whether or not it's there!)
            parameter = nextToken(tokens, pos);
            if(parameter.empty())
            {
                parameter = promptForString("#OrderId or -orderOffset or symbol or \"ALL\"");
            }
            else
            {
                --pos; // Don't consume this parameter yet.
            }
        }
    }
    if(parameter[0] == '#' || parameter[0] == '-' || isdigit(parameter[0]))
    {
        OrderPtr order;
        OrderBookPtr book;
        if(findExistingOrder(parameter, order, book))
        {
            out() << *order << std::endl;
            return true;
        }
    }

    // Not an order id.  Try for a symbol:
    std::string symbol = parameter;
    if(symbolIsDefined(symbol))
    {
        for(auto pOrder = orders_.begin(); pOrder != orders_.end(); ++pOrder)
        {
            const OrderPtr & order = pOrder->second;
            if(order->symbol() == symbol)
            {
                out() << order->verbose(verbose) << std::endl;
                order->verbose(false);
            }
        }
        auto book = findBook(symbol);
        if(!book)
        {
            out() << "--No order book for symbol" << symbol << std::endl;
        }
        else
        {
            book->log(out());
        }
        return true;
    }
    else if( symbol == "ALL")
    {
        for(auto pOrder = orders_.begin(); pOrder != orders_.end(); ++pOrder)
        {
            const OrderPtr & order = pOrder->second;
            out() << order->verbose(verbose) << std::endl;
            order->verbose(false);
        }

        for(auto pBook = books_.begin(); pBook != books_.end(); ++pBook)
        {
            out() << "Order book for " << pBook->first << std::endl;
            pBook->second->log(out());
        }
        return true;
    }
    else
    {
        out() << "--Unknown symbol: " << symbol << std::endl;
    }
    return false;
}

bool Market::doCreateTrader(const std::vector<std::string> & tokens, size_t pos)
{
    if (tokens.size() - pos < 3)
    {
        out() << "--Error: CREATE_TRADER requires <TraderID> <Name> <InitialCash>" << std::endl;
        return false;
    }
    std::string traderId = tokens[pos];
    std::string traderName = "";
    for (size_t i = pos + 1; i < tokens.size() - 1; ++i)
    {
        if (i > pos + 1) traderName += " ";
        traderName += tokens[i];
    }
    if (!traderName.empty() && traderName.front() == '"' && traderName.back() == '"')
    {
        traderName = traderName.substr(1, traderName.length() - 2);
    }
    
    double initialCash = std::stod(tokens.back());
    
    if (traders_.find(traderId) != traders_.end())
    {
        out() << "--Error: Trader ID " << traderId << " already exists." << std::endl;
        return false;
    }
    
    traders_[traderId] = Trader(traderId, traderName, initialCash);
    out() << "Created Trader account: ID=" << traderId << ", Name=" << traderName << ", Balance=$" << std::fixed << std::setprecision(2) << initialCash << std::endl;
    saveState();
    return true;
}

bool Market::doDepositFunds(const std::vector<std::string> & tokens, size_t pos)
{
    if (tokens.size() - pos < 2)
    {
        out() << "--Error: DEPOSIT_FUNDS requires <TraderID> <Amount>" << std::endl;
        return false;
    }
    std::string traderId = tokens[pos];
    double amount = std::stod(tokens[pos + 1]);
    
    auto it = traders_.find(traderId);
    if (it == traders_.end())
    {
        out() << "--Error: Trader ID " << traderId << " does not exist." << std::endl;
        return false;
    }
    
    it->second.cash_balance += amount;
    out() << "Deposited $" << std::fixed << std::setprecision(2) << amount << " into account " << traderId 
          << ". New Balance=$" << it->second.cash_balance << std::endl;
    saveState();
    return true;
}

bool Market::doViewAccount(const std::vector<std::string> & tokens, size_t pos)
{
    if (tokens.size() - pos < 1)
    {
        out() << "--Error: VIEW_ACCOUNT requires <TraderID>" << std::endl;
        return false;
    }
    std::string traderId = tokens[pos];
    
    auto it = traders_.find(traderId);
    if (it == traders_.end())
    {
        out() << "--Error: Trader ID " << traderId << " does not exist." << std::endl;
        return false;
    }
    
    const Trader & trader = it->second;
    out() << "==================================================" << std::endl;
    out() << "ACCOUNT STATUS FOR TRADER: " << trader.id << " (" << trader.name << ")" << std::endl;
    out() << "==================================================" << std::endl;
    out() << "Cash Balance: $" << std::fixed << std::setprecision(2) << trader.cash_balance << std::endl;
    out() << "--------------------------------------------------" << std::endl;
    out() << std::left << std::setw(12) << "Symbol" 
          << std::right << std::setw(8) << "Shares" 
          << std::setw(10) << "AvgPrice" 
          << std::setw(10) << "MktPrice" 
          << std::setw(10) << "RealPnL" 
          << std::setw(10) << "UnrealPnL" << std::endl;
    out() << "--------------------------------------------------" << std::endl;
    
    double totalPortfolioValue = 0.0;
    for (auto const& pair : trader.portfolio)
    {
        const Holding & h = pair.second;
        if (h.quantity == 0 && h.realized_pnl == 0.0)
            continue;
            
        double marketPrice = 0.0;
        auto book = findBook(h.symbol);
        if (book)
        {
            marketPrice = book->market_price();
        }
        
        double unrealizedPnL = 0.0;
        double refPrice = marketPrice;
        if (h.quantity != 0)
        {
            if (refPrice == 0.0)
            {
                refPrice = h.average_price;
            }
            unrealizedPnL = h.quantity * (refPrice - h.average_price);
            totalPortfolioValue += h.quantity * refPrice;
        }
        
        out() << std::left << std::setw(12) << h.symbol 
              << std::right << std::setw(8) << h.quantity 
              << std::setw(10) << std::fixed << std::setprecision(2) << h.average_price 
              << std::setw(10) << marketPrice 
              << std::setw(10) << h.realized_pnl 
              << std::setw(10) << unrealizedPnL << std::endl;
    }
    out() << "--------------------------------------------------" << std::endl;
    out() << "Net Portfolio Value: $" << std::fixed << std::setprecision(2) << totalPortfolioValue << std::endl;
    out() << "Total Account Value: $" << (trader.cash_balance + totalPortfolioValue) << std::endl;
    out() << "==================================================" << std::endl;
    return true;
}

/////////////////////////////
// Order book interactions

bool
Market::symbolIsDefined(const std::string & symbol)
{
    auto book = books_.find(symbol);
    return book != books_.end();
}

OrderBookPtr
Market::addBook(const std::string & symbol, bool useDepthBook)
{
    OrderBookPtr result;
    if(useDepthBook)
    {
        out() << "Create new depth order book for " << symbol << std::endl;
        DepthOrderBookPtr depthBook = std::make_shared<DepthOrderBook>(symbol);
        depthBook->set_bbo_listener(this);
        depthBook->set_depth_listener(this);
        result = depthBook;
    }
    else
    {
        out() << "Create new order book for " << symbol << std::endl;
        result = std::make_shared<OrderBook>(symbol);
    }
    result->set_order_listener(this);
    result->set_trade_listener(this);
    result->set_order_book_listener(this);
    books_[symbol] = result;
    return result;
}

OrderBookPtr
Market::findBook(const std::string & symbol)
{
    OrderBookPtr result;
    auto entry = books_.find(symbol);
    if(entry != books_.end())
    {
        result = entry->second;
    }
    return result;
}

bool Market::findExistingOrder(const std::vector<std::string> & tokens, size_t & position, OrderPtr & order, OrderBookPtr & book)
{
    ////////////////
    // Order ID
    std::string orderId = nextToken(tokens, position);
    trim(orderId);
    if(orderId.empty())
    {
        orderId = promptForString("Order Id#");
        trim(orderId);
    }
    // discard leading # if any
    if(orderId[0] == '#')
    {
        orderId = orderId.substr(1);
        trim(orderId);
        if(orderId.empty())
        {
            out() << "--Expecting #orderID" << std::endl;
            return false;
        }
    }

    if(orderId[0] == '-') // relative addressing
    {
        int32_t orderOffset = toInt32(orderId);
        if(orderOffset == INVALID_INT32)
        {
            out() << "--Expecting orderID or offset" << std::endl;
            return false;
        }
        uint32_t orderNumber = orderIdSeed_  + 1 + orderOffset;
        orderId = std::to_string(orderNumber);
    }
    return findExistingOrder(orderId, order, book);
}

bool Market::findExistingOrder(const std::string & orderId, OrderPtr & order, OrderBookPtr & book)
{
    auto orderPosition = orders_.find(orderId);
    if(orderPosition == orders_.end())
    {
        out() << "--Can't find OrderID #" << orderId << std::endl;
        return false;
    }

    order = orderPosition->second;
    std::string symbol = order->symbol();
    book = findBook(symbol);
    if(!book)
    {
        out() << "--No order book for symbol" << symbol << std::endl;
        return false;
    }
    return true;
}

/////////////////////////////////////
// Implement OrderListener interface

void 
Market::on_accept(const OrderPtr& order)
{
    order->onAccepted();
    out() << "\tAccepted: " <<*order<< std::endl;
}

void 
Market::on_reject(const OrderPtr& order, const char* reason)
{
    order->onRejected(reason);
    out() << "\tRejected: " <<*order<< ' ' << reason << std::endl;

}

void 
Market::on_fill(const OrderPtr& order, 
    const OrderPtr& matched_order, 
    liquibook::book::Quantity fill_qty, 
    liquibook::book::Cost fill_cost)
{
    order->onFilled(fill_qty, fill_cost);
    matched_order->onFilled(fill_qty, fill_cost);
    
    out() << (order->is_buy() ? "\tBought: " : "\tSold: ") 
        << fill_qty << " Shares for " << fill_cost << ' ' <<*order<< std::endl;
    out() << (matched_order->is_buy() ? "\tBought: " : "\tSold: ") 
        << fill_qty << " Shares for " << fill_cost << ' ' << *matched_order << std::endl;

    // Identify BUY and SELL orders
    OrderPtr buyOrder = order->is_buy() ? order : matched_order;
    OrderPtr sellOrder = order->is_buy() ? matched_order : order;

    std::string buyerId = buyOrder->trader_id();
    std::string sellerId = sellOrder->trader_id();
    std::string symbol = buyOrder->symbol();

    // Auto-create DEFAULT accounts if not registered
    if (traders_.find(buyerId) == traders_.end())
    {
        traders_[buyerId] = Trader(buyerId, buyerId == "DEFAULT" ? "Default Account" : buyerId, 1000000.0);
    }
    if (traders_.find(sellerId) == traders_.end())
    {
        traders_[sellerId] = Trader(sellerId, sellerId == "DEFAULT" ? "Default Account" : sellerId, 1000000.0);
    }

    double fill_price = (double)fill_cost / fill_qty;

    // Update Buyer cash and holdings
    Trader & buyer = traders_[buyerId];
    buyer.cash_balance -= fill_cost;
    Holding & bh = buyer.portfolio[symbol];
    bh.symbol = symbol;

    int64_t bQty = bh.quantity;
    double bAvg = bh.average_price;
    if (bQty >= 0)
    {
        // Buying long
        int64_t newQty = bQty + fill_qty;
        double newAvg = ((bQty * bAvg) + (fill_qty * fill_price)) / newQty;
        bh.quantity = newQty;
        bh.average_price = newAvg;
    }
    else
    {
        // Covering a short
        int64_t shortCovered = std::min((int64_t)fill_qty, -bQty);
        bh.realized_pnl += shortCovered * (bAvg - fill_price);
        int64_t remaining = fill_qty - shortCovered;
        if (remaining > 0)
        {
            bh.quantity = remaining;
            bh.average_price = fill_price;
        }
        else
        {
            bh.quantity = bQty + fill_qty;
            if (bh.quantity == 0) bh.average_price = 0.0;
        }
    }

    // Update Seller cash and holdings
    Trader & seller = traders_[sellerId];
    seller.cash_balance += fill_cost;
    Holding & sh = seller.portfolio[symbol];
    sh.symbol = symbol;

    int64_t sQty = sh.quantity;
    double sAvg = sh.average_price;
    if (sQty > 0)
    {
        // Selling long (closing/reducing)
        int64_t longClosed = std::min((int64_t)fill_qty, sQty);
        sh.realized_pnl += longClosed * (fill_price - sAvg);
        int64_t remaining = fill_qty - longClosed;
        if (remaining > 0)
        {
            sh.quantity = -remaining;
            sh.average_price = fill_price;
        }
        else
        {
            sh.quantity = sQty - fill_qty;
            if (sh.quantity == 0) sh.average_price = 0.0;
        }
    }
    else
    {
        // Short selling (opening/increasing short)
        int64_t newQty = sQty - fill_qty;
        double newAvg = ((-sQty * sAvg) + (fill_qty * fill_price)) / -newQty;
        sh.quantity = newQty;
        sh.average_price = newAvg;
    }

    // Print real-time updates
    out() << "\t[Portfolio Update] Buyer " << buyerId << " Cash Balance: $" 
          << std::fixed << std::setprecision(2) << buyer.cash_balance 
          << " | Position: " << bh.quantity << " shares of " << symbol << std::endl;
    out() << "\t[Portfolio Update] Seller " << sellerId << " Cash Balance: $" 
          << std::fixed << std::setprecision(2) << seller.cash_balance 
          << " | Position: " << sh.quantity << " shares of " << symbol << std::endl;

    // Phase 5: Track Trade Record
    static uint64_t tradeIdSeed = 0;
    if (tradeIdSeed == 0 && !trade_history_.empty()) {
        tradeIdSeed = trade_history_.back().trade_id;
    }
    ++tradeIdSeed;

    auto now = std::chrono::system_clock::now();
    std::time_t now_time = std::chrono::system_clock::to_time_t(now);
    char time_str[64];
    std::strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S", std::localtime(&now_time));

    TradeRecord record;
    record.trade_id = tradeIdSeed;
    record.symbol = symbol;
    record.quantity = fill_qty;
    record.price = fill_price;
    record.buyer = buyerId;
    record.seller = sellerId;
    record.timestamp = time_str;
    trade_history_.push_back(record);

    // Phase 6: Aggregate Market Statistics
    SymbolStats & stats = symbol_stats_[symbol];
    stats.total_trades += 1;
    stats.total_volume += fill_qty;
    stats.total_value += fill_cost;
    stats.sum_prices += fill_price;
    if (stats.highest_price == 0.0 || fill_price > stats.highest_price) {
        stats.highest_price = fill_price;
    }
    if (stats.lowest_price == 0.0 || fill_price < stats.lowest_price) {
        stats.lowest_price = fill_price;
    }

    Logger::log(Logger::INFO, "Trade execution: TradeID=" + std::to_string(tradeIdSeed) + ", Symbol=" + symbol + ", Qty=" + std::to_string(fill_qty) + ", Price=" + std::to_string(fill_price) + ", Buyer=" + buyerId + ", Seller=" + sellerId);
    saveState();
}

void 
Market::on_cancel(const OrderPtr& order)
{
    order->onCancelled();
    out() << "\tCanceled: " << *order<< std::endl;
    Logger::log(Logger::INFO, "Order cancelled: ID=" + order->order_id() + ", Symbol=" + order->symbol() + ", Trader=" + order->trader_id());
    saveState();
}

void Market::on_cancel_reject(const OrderPtr& order, const char* reason)
{
    order->onCancelRejected(reason);
    out() << "\tCancel Reject: " <<*order<< ' ' << reason << std::endl;
}

void Market::on_replace(const OrderPtr& order, 
    const int64_t& size_delta, 
    liquibook::book::Price new_price)
{
    order->onReplaced(size_delta, new_price);
    out() << "\tModify " ;
    if(size_delta != liquibook::book::SIZE_UNCHANGED)
    {
        out() << " QUANTITY  += " << size_delta;
    }
    if(new_price != liquibook::book::PRICE_UNCHANGED)
    {
        out() << " PRICE " << new_price;
    }
    out() <<*order<< std::endl;
    Logger::log(Logger::INFO, "Order modified: ID=" + order->order_id() + ", Symbol=" + order->symbol() + ", SizeDelta=" + std::to_string(size_delta) + ", NewPrice=" + std::to_string(new_price) + ", Trader=" + order->trader_id());
    saveState();
}

void 
Market::on_replace_reject(const OrderPtr& order, const char* reason)
{
    order->onReplaceRejected(reason);
    out() << "\tReplace Reject: " <<*order<< ' ' << reason << std::endl;
}

////////////////////////////////////
// Implement TradeListener interface

void 
Market::on_trade(const OrderBook* book, 
    liquibook::book::Quantity qty, 
    liquibook::book::Cost cost)
{
    out() << "\tTrade: " << qty <<  ' ' << book->symbol() << " Cost "  << cost  << std::endl;
}

/////////////////////////////////////////
// Implement OrderBookListener interface

void 
Market::on_order_book_change(const OrderBook* book)
{
    out() << "\tBook Change: " << ' ' << book->symbol() << std::endl;
}



/////////////////////////////////////////
// Implement BboListener interface
void 
Market::on_bbo_change(const DepthOrderBook * book, const BookDepth * depth)
{
    out() << "\tBBO Change: " << ' ' << book->symbol() 
        << (depth->changed() ? " Changed" : " Unchanged")
        << " Change Id: " << depth->last_change()
        << " Published: " << depth->last_published_change()
        << std::endl;

}

/////////////////////////////////////////
// Implement DepthListener interface
void 
Market::on_depth_change(const DepthOrderBook * book, const BookDepth * depth)
{
    out() << "\tDepth Change: " << ' ' << book->symbol();
    out() << (depth->changed() ? " Changed" : " Unchanged")
        << " Change Id: " << depth->last_change()
        << " Published: " << depth->last_published_change();
    publishDepth(out(), *depth);
    out() << std::endl;
}

// Logger implementation
void Market::Logger::log(Level lvl, const std::string& msg) {
    std::string prefix;
    switch (lvl) {
        case INFO: prefix = "[INFO]"; break;
        case WARNING: prefix = "[WARNING]"; break;
        case ERROR: prefix = "[ERROR]"; break;
    }
    std::cout << prefix << " " << msg << std::endl;
}

// saveState and loadState
void Market::saveState() {
    std::ofstream tf("traders_db.txt");
    if (tf.is_open()) {
        for (const auto& pair : traders_) {
            const Trader & t = pair.second;
            tf << "TRADER:" << t.id << ":" << t.name << ":" << t.cash_balance << "\n";
            for (const auto& hp : t.portfolio) {
                const Holding & h = hp.second;
                tf << "HOLDING:" << t.id << ":" << h.symbol << ":" << h.quantity << ":" << h.average_price << ":" << h.realized_pnl << "\n";
            }
        }
        tf.close();
    }
    
    std::ofstream of("orders_db.txt");
    if (of.is_open()) {
        for (const auto& pair : orders_) {
            const OrderPtr & o = pair.second;
            if (o->quantityOnMarket() > 0) {
                of << "ORDER:" << o->order_id() << ":" << (o->is_buy() ? "BUY" : "SELL") << ":"
                   << o->quantityOnMarket() << ":" << o->symbol() << ":" << o->price() << ":"
                   << o->stop_price() << ":" << (o->all_or_none() ? "1" : "0") << ":"
                   << (o->immediate_or_cancel() ? "1" : "0") << ":" << o->trader_id() << "\n";
            }
        }
        of.close();
    }

    std::ofstream thf("trades_db.txt");
    if (thf.is_open()) {
        for (const auto& r : trade_history_) {
            thf << "TRADE:" << r.trade_id << ":" << r.symbol << ":" << r.quantity << ":"
                << r.price << ":" << r.buyer << ":" << r.seller << ":" << r.timestamp << "\n";
        }
        thf.close();
    }
}

void Market::loadState() {
    std::ifstream tf("traders_db.txt");
    if (tf.is_open()) {
        traders_.clear();
        std::string line;
        while (std::getline(tf, line)) {
            if (line.empty()) continue;
            std::stringstream ss(line);
            std::string type;
            std::getline(ss, type, ':');
            if (type == "TRADER") {
                std::string id, name, cashStr;
                std::getline(ss, id, ':');
                std::getline(ss, name, ':');
                std::getline(ss, cashStr, ':');
                double cash = 0.0;
                if (!cashStr.empty()) {
                    cash = std::stod(cashStr);
                }
                traders_[id] = Trader(id, name, cash);
            } else if (type == "HOLDING") {
                std::string traderId, symbol, qtyStr, avgStr, realStr;
                std::getline(ss, traderId, ':');
                std::getline(ss, symbol, ':');
                std::getline(ss, qtyStr, ':');
                std::getline(ss, avgStr, ':');
                std::getline(ss, realStr, ':');
                
                if (traders_.find(traderId) != traders_.end()) {
                    Holding h;
                    h.symbol = symbol;
                    h.quantity = qtyStr.empty() ? 0 : std::stoll(qtyStr);
                    h.average_price = avgStr.empty() ? 0.0 : std::stod(avgStr);
                    h.realized_pnl = realStr.empty() ? 0.0 : std::stod(realStr);
                    traders_[traderId].portfolio[symbol] = h;
                }
            }
        }
        tf.close();
    }

    std::ifstream of("orders_db.txt");
    if (of.is_open()) {
        std::string line;
        uint32_t maxOrderId = 0;
        while (std::getline(of, line)) {
            if (line.empty()) continue;
            std::stringstream ss(line);
            std::string type;
            std::getline(ss, type, ':');
            if (type == "ORDER") {
                std::string oId, side, qtyStr, symbol, priceStr, stopStr, aonStr, iocStr, tId;
                std::getline(ss, oId, ':');
                std::getline(ss, side, ':');
                std::getline(ss, qtyStr, ':');
                std::getline(ss, symbol, ':');
                std::getline(ss, priceStr, ':');
                std::getline(ss, stopStr, ':');
                std::getline(ss, aonStr, ':');
                std::getline(ss, iocStr, ':');
                std::getline(ss, tId, ':');

                uint32_t idNum = std::stoul(oId);
                if (idNum > maxOrderId) maxOrderId = idNum;

                liquibook::book::Quantity quantity = std::stoul(qtyStr);
                liquibook::book::Price price = std::stoul(priceStr);
                liquibook::book::Price stopPrice = std::stoul(stopStr);
                bool aon = (aonStr == "1");
                bool ioc = (iocStr == "1");

                if (!symbolIsDefined(symbol)) {
                    addBook(symbol, false);
                }

                OrderPtr order = std::make_shared<Order>(oId, side == "BUY", quantity, symbol, price, stopPrice, aon, ioc, tId);
                orders_[oId] = order;

                const liquibook::book::OrderConditions AON(liquibook::book::oc_all_or_none);
                const liquibook::book::OrderConditions IOC(liquibook::book::oc_immediate_or_cancel);
                const liquibook::book::OrderConditions NOC(liquibook::book::oc_no_conditions);
                const liquibook::book::OrderConditions conditions = (aon ? AON : NOC) | (ioc ? IOC : NOC);

                OrderBookPtr book = findBook(symbol);
                if (book) {
                    order->onSubmitted();
                    book->add(order, conditions);
                }
            }
        }
        if (maxOrderId > orderIdSeed_) {
            orderIdSeed_ = maxOrderId;
        }
        of.close();
    }

    std::ifstream thf("trades_db.txt");
    if (thf.is_open()) {
        trade_history_.clear();
        symbol_stats_.clear();
        std::string line;
        while (std::getline(thf, line)) {
            if (line.empty()) continue;
            std::stringstream ss(line);
            std::string type;
            std::getline(ss, type, ':');
            if (type == "TRADE") {
                std::string tId, symbol, qtyStr, priceStr, buyer, seller, ts;
                std::getline(ss, tId, ':');
                std::getline(ss, symbol, ':');
                std::getline(ss, qtyStr, ':');
                std::getline(ss, priceStr, ':');
                std::getline(ss, buyer, ':');
                std::getline(ss, seller, ':');
                std::getline(ss, ts, ':');

                TradeRecord r;
                r.trade_id = std::stoull(tId);
                r.symbol = symbol;
                r.quantity = std::stoul(qtyStr);
                r.price = std::stod(priceStr);
                r.buyer = buyer;
                r.seller = seller;
                r.timestamp = ts;

                trade_history_.push_back(r);

                SymbolStats & stats = symbol_stats_[symbol];
                stats.total_trades += 1;
                stats.total_volume += r.quantity;
                stats.total_value += r.quantity * r.price;
                stats.sum_prices += r.price;
                if (stats.highest_price == 0.0 || r.price > stats.highest_price) {
                    stats.highest_price = r.price;
                }
                if (stats.lowest_price == 0.0 || r.price < stats.lowest_price) {
                    stats.lowest_price = r.price;
                }
            }
        }
        thf.close();
    }
}

// Memory and Benchmark helpers
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
size_t Market::getMemoryUsage() {
    PROCESS_MEMORY_COUNTERS pmc;
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return pmc.WorkingSetSize;
    }
    return 0;
}
#else
size_t Market::getMemoryUsage() { return 0; }
#endif

void Market::runBenchmark(uint32_t numOrders) {
    out() << "Starting Benchmark with " << numOrders << " orders..." << std::endl;
    
    std::ostream * originalLog = logFile_;
    std::stringstream dummyStream;
    logFile_ = &dummyStream; 
    
    if (!symbolIsDefined("MOCK")) {
        addBook("MOCK", false);
    }
    auto book = findBook("MOCK");
    
    if (traders_.find("TBUY") == traders_.end()) {
        traders_["TBUY"] = Trader("TBUY", "Bench Buyer", 100000000000.0);
    }
    if (traders_.find("TSELL") == traders_.end()) {
        traders_["TSELL"] = Trader("TSELL", "Bench Seller", 100000000000.0);
    }

    const liquibook::book::OrderConditions NOC(liquibook::book::oc_no_conditions);
    
    std::vector<OrderPtr> generatedOrders;
    generatedOrders.reserve(numOrders);
    for (uint32_t i = 0; i < numOrders; ++i) {
        bool buy = (i % 2 == 0);
        uint32_t price = 100 + (i % 10);
        uint32_t qty = 10;
        std::string oId = "B" + std::to_string(i);
        std::string tId = buy ? "TBUY" : "TSELL";
        
        OrderPtr order = std::make_shared<Order>(oId, buy, qty, "MOCK", price, 0, false, false, tId);
        generatedOrders.push_back(order);
    }
    
    size_t memBefore = getMemoryUsage();
    auto start = std::chrono::high_resolution_clock::now();
    
    for (uint32_t i = 0; i < numOrders; ++i) {
        book->add(generatedOrders[i], NOC);
    }
    
    auto end = std::chrono::high_resolution_clock::now();
    size_t memAfter = getMemoryUsage();
    
    logFile_ = originalLog;
    
    auto duration = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
    double seconds = (double)duration / 1000000000.0;
    double throughput = (double)numOrders / seconds;
    double latency = (double)duration / numOrders;
    double memUsedMB = (double)(memAfter - memBefore) / (1024.0 * 1024.0);
    if (memUsedMB < 0) memUsedMB = 0;
    
    out() << "Benchmark Results for " << numOrders << " orders:" << std::endl;
    out() << "  Total Duration: " << std::fixed << std::setprecision(4) << seconds << " seconds" << std::endl;
    out() << "  Throughput    : " << std::fixed << std::setprecision(2) << throughput << " orders/sec" << std::endl;
    out() << "  Avg Latency   : " << std::fixed << std::setprecision(2) << latency << " nanoseconds/order" << std::endl;
    out() << "  Memory Used   : " << std::fixed << std::setprecision(2) << memUsedMB << " MB" << std::endl;
    out() << "-------------------------------------------" << std::endl;
}

bool Market::doRunBenchmark(const std::vector<std::string> & tokens, size_t pos) {
    out() << "===========================================\n";
    out() << "RUNNING PERFORMANCE BENCHMARKS\n";
    out() << "===========================================\n";
    runBenchmark(100000);  // 100K
    runBenchmark(500000);  // 500K
    runBenchmark(1000000); // 1M
    out() << "===========================================\n";
    return true;
}

// Commands Implementation for history and analytics
bool Market::doViewTradeHistory(const std::vector<std::string> & tokens, size_t pos) {
    out() << "================================================================================\n";
    out() << "TRADE HISTORY\n";
    out() << "================================================================================\n";
    out() << std::left << std::setw(10) << "TradeID" 
          << std::setw(8) << "Symbol" 
          << std::right << std::setw(8) << "Qty" 
          << std::setw(12) << "Price" 
          << "  " << std::left << std::setw(12) << "Buyer" 
          << std::setw(12) << "Seller" 
          << "Timestamp\n";
    out() << "--------------------------------------------------------------------------------\n";
    for (const auto& r : trade_history_) {
        out() << std::left << std::setw(10) << r.trade_id 
              << std::setw(8) << r.symbol 
              << std::right << std::setw(8) << r.quantity 
              << std::setw(12) << std::fixed << std::setprecision(2) << r.price 
              << "  " << std::left << std::setw(12) << r.buyer 
              << std::setw(12) << r.seller 
              << r.timestamp << "\n";
    }
    out() << "================================================================================\n";
    return true;
}

bool Market::doViewSymbolHistory(const std::vector<std::string> & tokens, size_t pos) {
    if (tokens.size() - pos < 1) {
        out() << "--Error: VIEW_SYMBOL_HISTORY requires <Symbol>" << std::endl;
        return false;
    }
    std::string symbol = tokens[pos];
    out() << "================================================================================\n";
    out() << "TRADE HISTORY FOR SYMBOL: " << symbol << "\n";
    out() << "================================================================================\n";
    out() << std::left << std::setw(10) << "TradeID" 
          << std::right << std::setw(8) << "Qty" 
          << std::setw(12) << "Price" 
          << "  " << std::left << std::setw(12) << "Buyer" 
          << std::setw(12) << "Seller" 
          << "Timestamp\n";
    out() << "--------------------------------------------------------------------------------\n";
    for (const auto& r : trade_history_) {
        if (r.symbol == symbol) {
            out() << std::left << std::setw(10) << r.trade_id 
                  << std::right << std::setw(8) << r.quantity 
                  << std::setw(12) << std::fixed << std::setprecision(2) << r.price 
                  << "  " << std::left << std::setw(12) << r.buyer 
                  << std::setw(12) << r.seller 
                  << r.timestamp << "\n";
        }
    }
    out() << "================================================================================\n";
    return true;
}

bool Market::doExportTradesCSV(const std::vector<std::string> & tokens, size_t pos) {
    std::string filename = "trades.csv";
    if (tokens.size() - pos >= 1) {
        filename = tokens[pos];
    }
    std::ofstream file(filename);
    if (!file.is_open()) {
        out() << "--Error: Could not open file " << filename << " for writing." << std::endl;
        return false;
    }
    file << "TradeID,Symbol,Quantity,Price,Buyer,Seller,Timestamp\n";
    for (const auto& r : trade_history_) {
        file << r.trade_id << "," << r.symbol << "," << r.quantity << "," << r.price << ","
             << r.buyer << "," << r.seller << "," << r.timestamp << "\n";
    }
    file.close();
    out() << "Successfully exported " << trade_history_.size() << " trade records to " << filename << std::endl;
    return true;
}

bool Market::doViewMarketStats(const std::vector<std::string> & tokens, size_t pos) {
    uint64_t glob_trades = 0;
    uint64_t glob_volume = 0;
    double glob_value = 0.0;
    double glob_highest = 0.0;
    double glob_lowest = 0.0;
    double glob_sum_prices = 0.0;
    
    for (const auto& pair : symbol_stats_) {
        const SymbolStats & s = pair.second;
        glob_trades += s.total_trades;
        glob_volume += s.total_volume;
        glob_value += s.total_value;
        glob_sum_prices += s.sum_prices;
        if (glob_highest == 0.0 || s.highest_price > glob_highest) {
            glob_highest = s.highest_price;
        }
        if (glob_lowest == 0.0 || (s.lowest_price > 0 && s.lowest_price < glob_lowest) || glob_lowest == 0.0) {
            glob_lowest = s.lowest_price;
        }
    }
    
    double vwap = (glob_volume > 0) ? (glob_value / glob_volume) : 0.0;
    double avg_price = (glob_trades > 0) ? (glob_sum_prices / glob_trades) : 0.0;
    
    out() << "===========================================\n";
    out() << "GLOBAL MARKET STATISTICS\n";
    out() << "===========================================\n";
    out() << "Total Trades : " << glob_trades << "\n";
    out() << "Total Volume : " << glob_volume << "\n";
    out() << "Global VWAP  : $" << std::fixed << std::setprecision(2) << vwap << "\n";
    out() << "Highest Price: $" << glob_highest << "\n";
    out() << "Lowest Price : $" << glob_lowest << "\n";
    out() << "Avg Price    : $" << avg_price << "\n";
    out() << "===========================================\n";
    return true;
}

bool Market::doViewSymbolStats(const std::vector<std::string> & tokens, size_t pos) {
    if (tokens.size() - pos < 1) {
        out() << "--Error: VIEW_SYMBOL_STATS requires <Symbol>" << std::endl;
        return false;
    }
    std::string symbol = tokens[pos];
    auto it = symbol_stats_.find(symbol);
    if (it == symbol_stats_.end()) {
        out() << "No statistics available for symbol: " << symbol << std::endl;
        return true;
    }
    const SymbolStats & s = it->second;
    double vwap = (s.total_volume > 0) ? (s.total_value / s.total_volume) : 0.0;
    double avg_price = (s.total_trades > 0) ? (s.sum_prices / s.total_trades) : 0.0;
    
    out() << "===========================================\n";
    out() << "MARKET STATS FOR SYMBOL: " << symbol << "\n";
    out() << "===========================================\n";
    out() << "Total Trades : " << s.total_trades << "\n";
    out() << "Total Volume : " << s.total_volume << "\n";
    out() << "VWAP         : $" << std::fixed << std::setprecision(2) << vwap << "\n";
    out() << "Highest Price: $" << s.highest_price << "\n";
    out() << "Lowest Price : $" << s.lowest_price << "\n";
    out() << "Avg Price    : $" << avg_price << "\n";
    out() << "===========================================\n";
    return true;
}

bool Market::doExportAnalytics(const std::vector<std::string> & tokens, size_t pos) {
    std::string filename = "market_analytics.csv";
    if (tokens.size() - pos >= 1) {
        filename = tokens[pos];
    }
    std::ofstream file(filename);
    if (!file.is_open()) {
        out() << "--Error: Could not open file " << filename << " for writing." << std::endl;
        return false;
    }
    file << "Symbol,TotalTrades,TotalVolume,VWAP,HighestPrice,LowestPrice,AvgPrice\n";
    for (const auto& pair : symbol_stats_) {
        const std::string & symbol = pair.first;
        const SymbolStats & s = pair.second;
        double vwap = (s.total_volume > 0) ? (s.total_value / s.total_volume) : 0.0;
        double avg_price = (s.total_trades > 0) ? (s.sum_prices / s.total_trades) : 0.0;
        file << symbol << "," << s.total_trades << "," << s.total_volume << "," 
              << vwap << "," << s.highest_price << "," << s.lowest_price << "," << avg_price << "\n";
    }
    file.close();
    out() << "Successfully exported market analytics to " << filename << std::endl;
    return true;
}

}  // namespace orderentry
