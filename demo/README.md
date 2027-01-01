# Bonus · Live Binance order book

The demo connects to Binance Spot and displays the best bid, best ask, and spread for `BTCUSDT` using the project's C++ `BTreeBook`. It demonstrates live feed integration and recovery. The [core benchmarks](../README.md) cover latency and memory.

## Build and run

The demo was verified on Windows with MinGW-w64 UCRT64 and Python 3.13. You’ll need CMake, Git, the UCRT64 toolchain, and Python on `PATH`. The first build needs internet access to fetch TLX. The live demo uses public market data and requires no API key.

Run these commands in PowerShell from the repository root. Adjust the MinGW path if you installed it somewhere else.

```powershell
$env:Path = "C:\msys64\ucrt64\bin;$env:Path"
cmake -S . -B build-demo -G "MinGW Makefiles" -DCMAKE_CXX_COMPILER=g++ -DCMAKE_BUILD_TYPE=Release -DORDERBOOK_BUILD_DEMO=ON -DORDERBOOK_BUILD_TESTS=OFF -DORDERBOOK_BUILD_BENCHMARKS=OFF
cmake --build build-demo --target raven_book_worker --parallel
```

Create a local Python environment and install the WebSocket dependency.

```powershell
python -m venv .venv
& .\.venv\Scripts\python.exe -m pip install -r demo\requirements.txt
```

Start the live demo. Press Ctrl+C to stop.

```powershell
& .\.venv\Scripts\python.exe demo\binance_live.py
```

## How it works

The Python adapter opens the WebSocket and buffers depth events while fetching the REST snapshot. It loads the snapshot into C++, skips events already covered by it, and applies the remaining events in order. Python converts decimal prices and quantities to scaled integers and advances its update ID only after the C++ worker acknowledges the batch.

If the adapter detects a sequence gap or loses the connection, it pauses quotes, reconnects, and loads a fresh snapshot before resuming. The C++ worker returns the best bid and ask through its standard output pipe.

I chose Python for the adapter because I am new to network programming. Its HTTPS, WebSocket, and JSON libraries let me focus on synchronization and recovery while reusing the existing C++ order book.

| File | Role |
|---|---|
| [`binance_live.py`](binance_live.py) | Connects to Binance, synchronizes the feed, and prints live quotes. |
| [`binance_demo.py`](binance_demo.py) | Runs a deterministic offline scenario and provides the decimal conversion and worker commands used by both demos. |
| [`depth_sync.py`](depth_sync.py) | Classifies update ranges and checks whether buffered events can continue from a snapshot. |
| [`test_depth_sync.py`](test_depth_sync.py) | Tests the update sequence rules without a network connection. |
| [`book_worker.cpp`](book_worker.cpp) | Owns the `BTreeBook` and handles snapshot and update commands over standard input and output. |
| [`requirements.txt`](requirements.txt) | Pins the Python WebSocket dependency. |

## Verify recovery

Run the sequence tests and offline demo. The offline scenario verifies that a deliberate gap is detected before its updates reach C++ and that a fresh snapshot restores the book.

```powershell
& .\.venv\Scripts\python.exe -m unittest discover -s demo -p test_depth_sync.py -v
& .\.venv\Scripts\python.exe demo\binance_demo.py
```

To verify live recovery, deliberately close the WebSocket once after the demo starts receiving updates.

```powershell
& .\.venv\Scripts\python.exe demo\binance_live.py --disconnect-after 5
```

An excerpt from the live test shows quotes resuming after the second synchronization.

```text
SYNCING BTCUSDT
LIVE BTCUSDT at update 104720442348
...
TEST: closing WebSocket once to verify reconnect
SYNCING BTCUSDT
LIVE BTCUSDT at update 104720452645
BTCUSDT id=104720452645  bid=46598.82000000 x 0.07745000  ask=46598.83000000 x 2.42743000  spread=0.01000000
```

The `id` is the latest update acknowledged by the worker. Bid and ask prices are in USDT per BTC, the quantities after `x` are in BTC, and the spread is the best ask minus the best bid.
