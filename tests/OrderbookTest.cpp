#include <gtest/gtest.h>
#include <thread>
#include <vector>
#include "Orderbook.h"

namespace {
using T = OrderType;

OrderPointer Make(T type, OrderId id, Side side, Price price, Quantity qty) {
    return std::make_shared<Order>(type, id, side, price, qty);
}
OrderPointer Gtc(OrderId id, Side side, Price price, Quantity qty) {
    return Make(T::GoodTillCancel, id, side, price, qty);
}
}

TEST(Matching, BestPriceThenArrivalOrder) {
    Orderbook book;
    book.AddOrder(Gtc(1, Side::Sell, 101, 5));
    book.AddOrder(Gtc(2, Side::Sell, 100, 5));
    book.AddOrder(Gtc(3, Side::Sell, 100, 5));
    auto trades = book.AddOrder(Gtc(4, Side::Buy, 101, 15));
    ASSERT_EQ(trades.size(), 3u);
    EXPECT_EQ(trades[0].GetAskTrade().orderId_, 2);
    EXPECT_EQ(trades[1].GetAskTrade().orderId_, 3);
    EXPECT_EQ(trades[2].GetAskTrade().orderId_, 1);
    EXPECT_EQ(book.Size(), 0u);
}

TEST(Matching, TradesAtRestingPriceBothDirections) {
    Orderbook book;
    book.AddOrder(Gtc(1, Side::Sell, 100, 5));
    auto buy = book.AddOrder(Gtc(2, Side::Buy, 105, 5));
    ASSERT_EQ(buy.size(), 1u);
    EXPECT_EQ(buy[0].GetBidTrade().price_, 100);
    EXPECT_EQ(buy[0].GetAskTrade().price_, 100);

    book.AddOrder(Gtc(3, Side::Buy, 105, 5));
    auto sell = book.AddOrder(Gtc(4, Side::Sell, 100, 5));
    ASSERT_EQ(sell.size(), 1u);
    EXPECT_EQ(sell[0].GetAskTrade().price_, 105);
}

TEST(FillOrKill, FillsAcrossLevels) {
    Orderbook book;
    book.AddOrder(Gtc(1, Side::Sell, 100, 5));
    book.AddOrder(Gtc(2, Side::Sell, 101, 5));
    EXPECT_EQ(book.AddOrder(Make(T::FillOrKill, 3, Side::Buy, 101, 10)).size(), 2u);
    EXPECT_EQ(book.Size(), 0u);
}

TEST(FillOrKill, RejectsWhenLiquidityIsShort) {
    Orderbook book;
    book.AddOrder(Gtc(1, Side::Buy, 100, 5));
    EXPECT_TRUE(book.AddOrder(Make(T::FillOrKill, 2, Side::Sell, 100, 6)).empty());
    EXPECT_EQ(book.Size(), 1u);
}

TEST(FillAndKill, RemainderDoesNotRest) {
    Orderbook book;
    book.AddOrder(Gtc(1, Side::Sell, 100, 5));
    EXPECT_EQ(book.AddOrder(Make(T::FillAndKill, 2, Side::Buy, 100, 10)).size(), 1u);
    EXPECT_EQ(book.Size(), 0u);
}

TEST(Market, SweepsAndDoesNotRest) {
    Orderbook book;
    book.AddOrder(Gtc(1, Side::Sell, 100, 5));
    book.AddOrder(Gtc(2, Side::Sell, 110, 5));
    EXPECT_EQ(book.AddOrder(std::make_shared<Order>(3, Side::Buy, 12)).size(), 2u);
    EXPECT_EQ(book.Size(), 0u);
}

TEST(Market, EmptyOppositeSideIsRejected) {
    Orderbook book;
    EXPECT_TRUE(book.AddOrder(std::make_shared<Order>(1, Side::Sell, 5)).empty());
    EXPECT_EQ(book.Size(), 0u);
}

TEST(Validation, RejectsBadAndDuplicateOrders) {
    Orderbook book;
    book.AddOrder(Gtc(1, Side::Buy, 100, 0));
    book.AddOrder(Gtc(2, Side::Buy, 0, 5));
    EXPECT_EQ(book.Size(), 0u);
    book.AddOrder(Gtc(3, Side::Buy, 100, 5));
    book.AddOrder(Gtc(3, Side::Buy, 101, 5));
    EXPECT_EQ(book.Size(), 1u);
}

TEST(Cancel, RemovesOrderAndEmptyLevel) {
    Orderbook book;
    book.AddOrder(Gtc(1, Side::Buy, 100, 5));
    book.CancelOrder(1);
    book.CancelOrder(1);
    EXPECT_TRUE(book.GetOrderInfos().GetBids().empty());
}

TEST(Modify, RepriceCanTradeAndBadRequestIsIgnored) {
    Orderbook book;
    book.AddOrder(Gtc(1, Side::Sell, 105, 5));
    book.AddOrder(Gtc(2, Side::Buy, 100, 5));
    book.ModifyOrder({2, Side::Buy, 100, 0});
    EXPECT_EQ(book.Size(), 2u);
    EXPECT_EQ(book.ModifyOrder({2, Side::Buy, 105, 5}).size(), 1u);
    EXPECT_EQ(book.Size(), 0u);
}

TEST(Concurrency, ParallelAddAndCancel) {
    Orderbook book;
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
        threads.emplace_back([&book, t] {
            for (int i = 0; i < 2000; ++i) {
                const OrderId id = t * 10000 + i;
                book.AddOrder(Make(i % 3 ? T::GoodTillCancel : T::FillOrKill, id,
                                   t % 2 ? Side::Buy : Side::Sell, 100 + i % 5, 1 + i % 7));
                if (i % 4 == 0) book.CancelOrder(id);
                book.GetOrderInfos();
            }
        });
    for (auto& th : threads) th.join();
    auto depth = book.GetOrderInfos();
    if (!depth.GetBids().empty() && !depth.GetAsks().empty())
        EXPECT_LT(depth.GetBids()[0].price, depth.GetAsks()[0].price);
}

TEST(Lifetime, RepeatedConstructionShutsDownCleanly) {
    for (int i = 0; i < 500; ++i) Orderbook book;
}
