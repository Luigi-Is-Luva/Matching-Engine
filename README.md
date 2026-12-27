# Order Book

This is a small order book written in C++20. An order book is the part of a stock exchange that keeps track of who wants to buy, who wants to sell, and at what price. The program that runs it is often called a matching engine.

When a buyer and a seller agree on a price, the book matches them and a trade happens. Until then, their orders wait in the book:

| Buyers | Sellers |
| --- | --- |
| 10 shares at 99 | 5 shares at 101 |
| 20 shares at 98 | 8 shares at 102 |

Nobody agrees here yet. If someone new offers to buy 5 shares at 101, they are matched with the first seller and both orders are done.

The best price always goes first. If two orders have the same price, the older one goes first.

## Order types

| Type | What happens to it |
| --- | --- |
| GoodTillCancel | Waits until it is filled or cancelled. |
| GoodForDay | The same, but it is also cancelled at 4 PM. |
| FillAndKill | Trades as much as it can right away. The rest is cancelled. |
| FillOrKill | Trades completely right away, or not at all. |
| Market | Trades right away at the best prices available. Anything left over waits in the book. |

You can also cancel an order or change it. A changed order goes to the back of the line.

## Using it

You need Windows and a compiler that supports C++20. It was tested with g++ 14.2 and Visual C++ 2022.

The [main.cpp](main.cpp) in this project is only a starting point: it makes an empty book and stops. Here is a small example you can put in it:

```cpp
#include "Orderbook.h"

#include <iostream>

int main()
{
    Orderbook orderbook;

    // Order 1: buy 10 at a price of 100. Nobody is selling yet, so it waits.
    orderbook.AddOrder(std::make_shared<Order>(OrderType::GoodTillCancel, 1, Side::Buy, 100, 10));

    // Order 2: sell 4 at a price of 100. This matches order 1, so we get a trade back.
    const Trades trades = orderbook.AddOrder(std::make_shared<Order>(OrderType::GoodTillCancel, 2, Side::Sell, 100, 4));

    std::cout << "Trades: " << trades.size() << ", orders still waiting: " << orderbook.Size() << "\n";
}
```

Build it and run it:

```
g++ -std=c++20 main.cpp Orderbook.cpp -o Orderbook.exe
.\Orderbook.exe
```

It prints `Trades: 1, orders still waiting: 1`. Order 1 is still there because 6 of its 10 shares have not been sold yet.

## How fast is it?

[benchmark.cpp](benchmark.cpp) fills the book with waiting orders and then times 2,000 random actions: about 45% new orders that wait, 45% cancels and 10% orders that match right away. All orders are created before the timer starts, so only the book is timed.

```
g++ -std=c++20 -O2 benchmark.cpp Orderbook.cpp -o benchmark.exe
.\benchmark.exe
```

| Orders waiting in the book | Speed | p50 | p99 |
| --- | --- | --- | --- |
| 1,000 | 0.69 million orders per second | 1,240 ns | 5,010 ns |
| 10,000 | 0.56 million orders per second | 1,650 ns | 6,080 ns |

These are the middle results of 10 launches on a laptop (Intel Core i5-1035G7, Windows 11, g++ 14.2, running on battery).

How to read them:

- **Speed** counts every new order, cancel and match as one order.
- **p50** is the typical time for one order: half were faster, half were slower. **p99** is the slow end: 99% were faster.
- p50 and p99 are averages over groups of 100 orders, because a PC's clock is too coarse to time a single order. A single very slow order gets hidden in its group.
- **A bigger book is slower.** With 10,000 waiting orders, a typical order takes about a third longer than with 1,000.
- **The results move around.** Between launches, speed went from 0.50 to 0.76 million with 1,000 waiting orders, and from 0.23 to 0.77 million with 10,000. Run it several times before you trust a small difference.

The benchmark only uses GoodTillCancel orders, because of the first problem below.

## Known problems

The order book code is an unchanged copy of the original (see [Credits](#credits)), and these problems are part of it:

1. **A FillAndKill order that is only partly filled freezes the program.** With Visual C++ it throws an error instead.
2. **FillOrKill sometimes decides wrong.** It can refuse an order it could have filled, or accept one it can't. This happens after two orders trade at the same price and one of them has some quantity left.
3. **The program can hang when it closes.** This is rare, and mostly happens when a book is closed right after it was created. The tests do exactly that, so they get stuck once in a while too (3 times in 150 launches with g++).
4. **Reading the book from a second thread can crash it.** `GetOrderInfos` does not wait its turn while another thread is adding orders.
5. **Orders with a quantity of 0 are accepted.** They wait in the book and then "trade" 0 shares.
6. **Adding an order is slower than it needs to be.** Every time, the book sets aside memory for as many trades as it has orders, even when nothing trades ([Orderbook.cpp, line 187](Orderbook.cpp#L187)). In a test copy without that line, adding an order took about half as long.

## Tests

The 7 tests in [OrderbookTest](OrderbookTest) use GoogleTest. You need Visual Studio 2022 or its Build Tools. Open "Developer PowerShell for VS 2022", go to the project folder and run:

```
msbuild Orderbook.sln -t:restore -p:RestorePackagesConfig=true
msbuild Orderbook.sln -p:Configuration=Debug -p:Platform=x64
cd OrderbookTest
..\x64\Debug\OrderbookTest.exe
```

A few things to know:

- The build shows a lot of warnings. That is normal for this project.
- If it can't find the right Windows SDK, add the version you have to the second line, for example `-p:WindowsTargetPlatformVersion=10.0.22621.0`.
- Stick to Debug and x64, because the other build settings don't turn on C++20.
- If the tests get stuck, that is problem 3 from the list above. Press Ctrl+C and run them again.

## Files

| File | What it is |
| --- | --- |
| [Orderbook.h](Orderbook.h), [Orderbook.cpp](Orderbook.cpp) | The order book: adding, cancelling, changing and matching orders |
| [Order.h](Order.h) | A single order |
| [Trade.h](Trade.h) | The two sides of a trade |
| [benchmark.cpp](benchmark.cpp) | The speed test |
| [main.cpp](main.cpp) | An empty starting point |
| [OrderbookTest](OrderbookTest) | The tests |

The other `.h` files are small building blocks, such as the list of order types.

