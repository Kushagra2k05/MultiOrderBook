
#include "Orderbook.h"

#include <algorithm> 
#include <numeric>   
#include <iostream>  
#include <ctime>     



Orderbook::Orderbook()
{
    // The browser build is single-threaded, so it has no expiry thread.
#ifndef __EMSCRIPTEN__
    ordersPruneThread_ = std::thread{ [this] { PruneGoodForDayOrders(); } };
#endif
}

Orderbook::~Orderbook() noexcept
{
    {
        // Set the flag under the waiter's mutex so the wake-up cannot be lost.
        std::scoped_lock lock(shutdownMutex_);
        shutdown_.store(true, std::memory_order_release);
    }
    shutdownConditionVariable_.notify_one();

    if (ordersPruneThread_.joinable())
        ordersPruneThread_.join();
}


size_t Orderbook::Size() const
{
    std::scoped_lock lock(bookMutex_);
    return orders_.size();
}


bool Orderbook::CanMatch(Side side, Price price) const
{
    std::scoped_lock lock(bookMutex_);
    return CanMatchUnlocked(side, price);
}

bool Orderbook::CanMatchUnlocked(Side side, Price price) const
{
    if (side == Side::Buy)
        return !asks_.empty() && price >= asks_.begin()->first;

    return !bids_.empty() && price <= bids_.begin()->first;
}

// ---------------- CanFullyFill (used by FOK) ----------------
bool Orderbook::CanFullyFill(Side side, Price price, Quantity quantity) const
{
    std::scoped_lock lock(bookMutex_);
    return CanFullyFillUnlocked(side, price, quantity);
}

bool Orderbook::CanFullyFillUnlocked(Side side, Price price, Quantity quantity) const
{
    if (!CanMatchUnlocked(side, price))
        return false;

    // Walk the opposite side from the best price until the limit is passed.
    auto walk = [&](const auto& levels, auto withinLimit)
    {
        for (const auto& [levelPrice, orders] : levels) {
            if (!withinLimit(levelPrice))
                break;

            for (const auto& order : orders) {
                if (quantity <= order->GetRemainingQuantity())
                    return true;
                quantity -= order->GetRemainingQuantity();
            }
        }
        return false;
    };

    if (side == Side::Buy)
        return walk(asks_, [price](Price p) { return p <= price; });

    return walk(bids_, [price](Price p) { return p >= price; });
}

// Trades execute at the resting order's price, not the incoming order's.
Traders Orderbook::MatchOrdersUnlocked(Side aggressor)
{
    Traders trades;

    while (!bids_.empty() && !asks_.empty())
    {
        auto bidIt = bids_.begin();
        auto askIt = asks_.begin();

        if (bidIt->first < askIt->first)
            break;

        auto& bidList = bidIt->second;
        auto& askList = askIt->second;
        const Price tradePrice = aggressor == Side::Buy ? askIt->first : bidIt->first;

        while (!bidList.empty() && !askList.empty())
        {
            auto bid = bidList.front();
            auto ask = askList.front();

            Quantity qty = std::min(bid->GetRemainingQuantity(), ask->GetRemainingQuantity());

            bid->Fill(qty);
            ask->Fill(qty);

            trades.emplace_back(
                TradeInfo{ bid->GetOrderId(), tradePrice, qty },
                TradeInfo{ ask->GetOrderId(), tradePrice, qty }
            );

            if (bid->IsFilled()) {
                orders_.erase(bid->GetOrderId());
                bidList.pop_front();
            }
            if (ask->IsFilled()) {
                orders_.erase(ask->GetOrderId());
                askList.pop_front();
            }
        }

        if (bidList.empty()) bids_.erase(bidIt);
        if (askList.empty()) asks_.erase(askIt);
    }

    return trades;
}

// ---------------- Add Order ----------------

Traders Orderbook::AddOrder(OrderPointer order)
{
    std::scoped_lock lock(bookMutex_);
    return AddOrderUnlocked(std::move(order));
}

Traders Orderbook::AddOrderUnlocked(OrderPointer order)
{
    if (!order || order->GetRemainingQuantity() <= 0 || orders_.contains(order->GetOrderId()))
        return {};

    const Side side = order->GetSide();

    if (order->GetOrderType() == OrderType::Market)
    {
        if (side == Side::Buy) {
            if (asks_.empty()) return {};
            order->ToFillAndKill(asks_.rbegin()->first); // highest ask
        } else {
            if (bids_.empty()) return {};
            order->ToFillAndKill(bids_.rbegin()->first); // lowest bid
        }
    }

    if (order->GetPrice() <= 0)
        return {};

    if (order->GetOrderType() == OrderType::FillAndKill && !CanMatchUnlocked(side, order->GetPrice()))
        return {};

    // Checked under the same lock as the insert, so the book cannot change in between.
    if (order->IsFillOrKill() &&
        !CanFullyFillUnlocked(side, order->GetPrice(), order->GetRemainingQuantity()))
        return {};

    auto& level = side == Side::Buy ? bids_[order->GetPrice()] : asks_[order->GetPrice()];
    level.push_back(order);
    orders_.insert({ order->GetOrderId(), { order, std::prev(level.end()) } });

    Traders trades = MatchOrdersUnlocked(side);

    // A Fill-And-Kill remainder never rests.
    if (order->GetOrderType() == OrderType::FillAndKill)
        CancelOrderInternal(order->GetOrderId());

    return trades;
}

// ---------------- Cancel and modify ----------------

void Orderbook::CancelOrder(OrderId id)
{
    std::scoped_lock lock(bookMutex_);
    CancelOrderInternal(id);
}

void Orderbook::CancelOrderInternal(OrderId orderId)
{
    const auto found = orders_.find(orderId);
    if (found == orders_.end())
        return;

    const OrderPointer order = found->second.order_;
    const auto location = found->second.location_;
    orders_.erase(found);

    auto eraseFrom = [&](auto& levels)
    {
        auto level = levels.find(order->GetPrice());
        level->second.erase(location);
        if (level->second.empty())
            levels.erase(level);
    };

    if (order->GetSide() == Side::Sell)
        eraseFrom(asks_);
    else
        eraseFrom(bids_);
}

// The request's quantity becomes the new open quantity. Invalid requests leave
// the original order untouched.
Traders Orderbook::ModifyOrder(const OrderModify& req)
{
    std::scoped_lock lock(bookMutex_);

    const auto found = orders_.find(req.GetOrderId());
    if (found == orders_.end() || req.GetPrice() <= 0 || req.GetQuantity() <= 0)
        return {};

    const OrderType type = found->second.order_->GetOrderType();
    CancelOrderInternal(req.GetOrderId());

    return AddOrderUnlocked(std::make_shared<Order>(
        type, req.GetOrderId(), req.GetSide(), req.GetPrice(), req.GetQuantity()));
}


OrderbookLevelInfos Orderbook::GetOrderInfos() const
{
    std::scoped_lock lock(bookMutex_);

    levelInfos bidInfos, askInfos;

    bidInfos.reserve(bids_.size());
    askInfos.reserve(asks_.size());

    auto CreateLevel = [&](Price price, const OrderPointers& list)
    {
        Quantity total = std::accumulate(
            list.begin(),
            list.end(),
            Quantity(0),
            [](Quantity acc, const OrderPointer& o) {
                return acc + o->GetRemainingQuantity();
            }
        );
        return levelInfo{ price, total };
    };

    for (const auto& [price, orders] : bids_)
        bidInfos.push_back(CreateLevel(price, orders));

    for (const auto& [price, orders] : asks_)
        askInfos.push_back(CreateLevel(price, orders));

    return OrderbookLevelInfos(bidInfos, askInfos);
}


void Orderbook::PruneGoodForDayOrders()
{
    using namespace std::chrono;

    const auto marketClose = hours(16);  

    while (true)
    {
        const auto now = system_clock::now();
        std::time_t now_c = system_clock::to_time_t(now);
        std::tm now_parts{};
#if defined(_WIN32)
        localtime_s(&now_parts, &now_c);
#else
        localtime_r(&now_c, &now_parts);
#endif

        
        if (now_parts.tm_hour >= marketClose.count())
            now_parts.tm_mday += 1;

        
        now_parts.tm_hour = marketClose.count();
        now_parts.tm_min = 0;
        now_parts.tm_sec = 0;
        now_parts.tm_isdst = -1;

        const auto nextPruneTime = system_clock::from_time_t(std::mktime(&now_parts));

        {
            std::unique_lock<std::mutex> waitLock(shutdownMutex_);

            // Returns true only on shutdown; spurious wake-ups keep waiting.
            if (shutdownConditionVariable_.wait_until(waitLock, nextPruneTime,
                    [this] { return shutdown_.load(std::memory_order_acquire); }))
                return;
        }

        std::scoped_lock bookLock(bookMutex_);

        OrderIds toCancel;
        for (const auto& [id, entry] : orders_)
            if (entry.order_->IsGoodForDay())
                toCancel.push_back(id);

        for (const auto id : toCancel)
            CancelOrderInternal(id);
    }
}
