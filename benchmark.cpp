// Measures how fast the order book is.
//
//   Build:  g++ -std=c++20 -O2 benchmark.cpp Orderbook.cpp -o benchmark.exe
//   Run:    .\benchmark.exe

#include "Orderbook.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <iostream>
#include <random>
#include <thread>
#include <vector>

using Clock = std::chrono::steady_clock;

constexpr int ActionsPerRun = 2000;
constexpr int SpeedRuns = 9;     // an odd number, so the median is simply the middle result
constexpr int LatencyRuns = 50;
constexpr int GroupSize = 100;   // the clock is too coarse to time orders one by one
static_assert(ActionsPerRun % GroupSize == 0);

// Buyers wait below the middle price and sellers above it, so waiting orders never match each other.
constexpr Price MiddlePrice = 10000;
constexpr Price PriceRange = 100;
constexpr int MaxQuantity = 100;

// Always starts from the same number, so every launch does exactly the same actions.
std::mt19937 randomEngine{ 1 };

// One thing to do to the book: add an order or, if there is no order, cancel an earlier one.
struct Action
{
    OrderPointer order_;
    OrderId cancelId_{ };
};

// Everything one run needs. All of it is created before the timer starts.
struct Plan
{
    std::vector<OrderPointer> waitingOrders_;
    std::vector<Action> actions_;
};

int RandomBetween(int lowest, int highest)
{
    return std::uniform_int_distribution<int>{ lowest, highest }(randomEngine);
}

bool CoinFlip()
{
    return RandomBetween(0, 1) == 1;
}

OrderPointer MakeOrder(OrderId id, Side side, Price price)
{
    // Only GoodTillCancel for now, because a partly filled FillAndKill order freezes the book.
    return std::make_shared<Order>(OrderType::GoodTillCancel, id, side, price, RandomBetween(1, MaxQuantity));
}

// An order that has to wait, because nobody on the other side accepts its price.
OrderPointer MakeWaitingOrder(OrderId id)
{
    const Price distance = RandomBetween(1, PriceRange);
    return CoinFlip()
        ? MakeOrder(id, Side::Buy, MiddlePrice - distance)
        : MakeOrder(id, Side::Sell, MiddlePrice + distance);
}

// An order that matches right away, because its price beats everything on the other side.
OrderPointer MakeMatchingOrder(OrderId id)
{
    const Price distance = 2 * PriceRange;
    return CoinFlip()
        ? MakeOrder(id, Side::Buy, MiddlePrice + distance)
        : MakeOrder(id, Side::Sell, MiddlePrice - distance);
}

// Every book starts a background thread. This short pause lets it start up and go to sleep,
// so it can't disturb the timing. Closing a book before that point can also make it hang.
void WaitForBackgroundThread()
{
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
}

// Takes a random order out of the list and returns its id. Orders that were already matched
// have left the book, so we skip those until we find one that is still waiting.
OrderId TakeWaitingOrder(std::vector<OrderPointer>& orders)
{
    while (true)
    {
        const int last = static_cast<int>(orders.size()) - 1;
        std::swap(orders[RandomBetween(0, last)], orders[last]);

        const OrderPointer order = orders.back();
        orders.pop_back();

        if (!order->IsFilled())
            return order->GetOrderId();
    }
}

// Picks the random actions for one run. Every action is also tried on a practice book, so we
// know which orders are still waiting and never plan to cancel one that is already gone.
Plan MakePlan(int waitingOrderCount)
{
    Orderbook practiceBook;
    WaitForBackgroundThread();

    Plan plan;
    std::vector<OrderPointer> practiceOrders;
    OrderId nextId = 1;

    // Matching changes an order, so the practice book gets its own copy.
    auto Practice = [&](const OrderPointer& order)
    {
        practiceOrders.push_back(std::make_shared<Order>(*order));
        practiceBook.AddOrder(practiceOrders.back());
    };

    for (int i = 0; i < waitingOrderCount; ++i)
    {
        plan.waitingOrders_.push_back(MakeWaitingOrder(nextId++));
        Practice(plan.waitingOrders_.back());
    }

    for (int i = 0; i < ActionsPerRun; ++i)
    {
        // 45% cancels, 45% new orders that wait, 10% new orders that match right away.
        const int percent = RandomBetween(1, 100);

        if (percent <= 45)
        {
            const OrderId id = TakeWaitingOrder(practiceOrders);
            practiceBook.CancelOrder(id);
            plan.actions_.push_back({ nullptr, id });
        }
        else
        {
            const OrderPointer order = percent <= 90 ? MakeWaitingOrder(nextId++) : MakeMatchingOrder(nextId++);
            Practice(order);
            plan.actions_.push_back({ order });
        }
    }

    return plan;
}

void FillBook(Orderbook& orderbook, const Plan& plan)
{
    WaitForBackgroundThread();

    for (const OrderPointer& order : plan.waitingOrders_)
        orderbook.AddOrder(order);
}

void Perform(Orderbook& orderbook, const Action& action)
{
    if (action.order_)
        orderbook.AddOrder(action.order_);
    else
        orderbook.CancelOrder(action.cancelId_);
}

double NanosecondsSince(Clock::time_point start)
{
    return std::chrono::duration<double, std::nano>(Clock::now() - start).count();
}

// Returns the orders per second of every run, sorted from slowest to fastest.
std::vector<double> MeasureSpeed(int waitingOrderCount)
{
    std::vector<double> ordersPerSecond;

    for (int run = 0; run < SpeedRuns; ++run)
    {
        const Plan plan = MakePlan(waitingOrderCount);
        Orderbook orderbook;
        FillBook(orderbook, plan);

        const auto start = Clock::now();
        for (const Action& action : plan.actions_)
            Perform(orderbook, action);
        const double nanoseconds = NanosecondsSince(start);

        ordersPerSecond.push_back(ActionsPerRun / nanoseconds * 1e9);
    }

    std::sort(ordersPerSecond.begin(), ordersPerSecond.end());
    return ordersPerSecond;
}

// Returns the average time per order of every group, sorted from fastest to slowest.
std::vector<double> MeasureLatency(int waitingOrderCount)
{
    std::vector<double> groupAverages;

    for (int run = 0; run < LatencyRuns; ++run)
    {
        const Plan plan = MakePlan(waitingOrderCount);
        Orderbook orderbook;
        FillBook(orderbook, plan);

        for (int first = 0; first < ActionsPerRun; first += GroupSize)
        {
            const auto start = Clock::now();
            for (int i = first; i < first + GroupSize; ++i)
                Perform(orderbook, plan.actions_[i]);
            groupAverages.push_back(NanosecondsSince(start) / GroupSize);
        }
    }

    std::sort(groupAverages.begin(), groupAverages.end());
    return groupAverages;
}

// Finds the value that sits this far up a sorted list: 50 is the middle, 99 is almost the end.
double Percentile(const std::vector<double>& sorted, int percent)
{
    return sorted[(sorted.size() - 1) * percent / 100];
}

int main()
{
    std::cout << std::format("Each run does {} random actions: 45% adds, 45% cancels, 10% orders that match right away.\n", ActionsPerRun);

    for (const int waitingOrders : { 1000, 10000 })
    {
        const auto speed = MeasureSpeed(waitingOrders);
        const auto latency = MeasureLatency(waitingOrders);

        std::cout << std::format("\nWith {} orders waiting in the book\n", waitingOrders);
        std::cout << std::format("  Speed: {:.2f} million orders per second (median of {} runs, slowest {:.2f}, fastest {:.2f})\n",
            Percentile(speed, 50) / 1e6, SpeedRuns, speed.front() / 1e6, speed.back() / 1e6);
        std::cout << std::format("  p50:   {:.0f} ns per order\n", Percentile(latency, 50));
        std::cout << std::format("  p99:   {:.0f} ns per order\n", Percentile(latency, 99));
    }

    std::cout << std::format("\np50 and p99 are averages over groups of {} orders, so a single slow order gets smoothed out.\n", GroupSize);
}
