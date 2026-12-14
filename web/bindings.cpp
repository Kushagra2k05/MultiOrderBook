// Exposes the matching engine to JavaScript. Every call returns JSON.
#include <emscripten/emscripten.h>

#include <map>
#include <memory>
#include <string>

#include "Orderbook.h"

namespace {
std::unique_ptr<Orderbook> book = std::make_unique<Orderbook>();
std::map<OrderId, OrderPointer> resting; // our view of orders still open
OrderId nextId = 1;
std::string reply;

std::string num(long long v) { return std::to_string(v); }

std::string levels(const levelInfos& side) {
    std::string out = "[";
    for (const auto& l : side)
        out += (out.size() > 1 ? "," : "") + ("[" + num(l.price) + "," + num(l.quantity) + "]");
    return out + "]";
}
}

extern "C" {

EMSCRIPTEN_KEEPALIVE void ob_reset() {
    book = std::make_unique<Orderbook>();
    resting.clear();
    nextId = 1;
}

// type: 0 limit (GTC), 2 FAK, 3 FOK, 4 market. side: 0 buy, 1 sell.
EMSCRIPTEN_KEEPALIVE const char* ob_place(int type, int side, int price, int qty) {
    const OrderId id = nextId++;
    const auto kind = static_cast<OrderType>(type);
    const auto s = side == 0 ? Side::Buy : Side::Sell;
    auto order = kind == OrderType::Market
        ? std::make_shared<Order>(id, s, qty)
        : std::make_shared<Order>(kind, id, s, price, qty);

    const Traders trades = book->AddOrder(order);

    std::string list = "[";
    for (const auto& t : trades) {
        const auto& bid = t.GetBidTrade();
        const auto& ask = t.GetAskTrade();
        list += (list.size() > 1 ? "," : "") +
            ("{\"price\":" + num(bid.price_) + ",\"qty\":" + num(bid.quantity_) +
             ",\"buy\":" + num(bid.orderId_) + ",\"sell\":" + num(ask.orderId_) + "}");
    }
    list += "]";

    const bool rests = kind == OrderType::GoodTillCancel && qty > 0 && price > 0 && !order->IsFilled();
    if (rests) resting[id] = order;
    std::erase_if(resting, [](const auto& e) { return e.second->IsFilled(); });

    reply = "{\"id\":" + num(id) +
            ",\"filled\":" + num(order->GetInitialQuantity() - order->GetRemainingQuantity()) +
            ",\"rests\":" + (rests ? "true" : "false") + ",\"trades\":" + list + "}";
    return reply.c_str();
}

EMSCRIPTEN_KEEPALIVE void ob_cancel(int id) {
    book->CancelOrder(id);
    resting.erase(id);
}

EMSCRIPTEN_KEEPALIVE const char* ob_state() {
    const auto depth = book->GetOrderInfos();
    std::string orders = "[";
    for (const auto& [id, o] : resting)
        orders += (orders.size() > 1 ? "," : "") +
            ("{\"id\":" + num(id) + ",\"side\":" + (o->GetSide() == Side::Buy ? "0" : "1") +
             ",\"price\":" + num(o->GetPrice()) + ",\"qty\":" + num(o->GetRemainingQuantity()) + "}");
    reply = "{\"bids\":" + levels(depth.GetBids()) + ",\"asks\":" + levels(depth.GetAsks()) +
            ",\"orders\":" + orders + "]}";
    return reply.c_str();
}
}
