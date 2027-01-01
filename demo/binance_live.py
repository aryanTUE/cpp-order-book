import argparse
import asyncio
import json
from pathlib import Path
import subprocess
from urllib.error import HTTPError, URLError
from urllib.request import urlopen

from websockets.asyncio.client import connect
from websockets.exceptions import InvalidStatus, WebSocketException

from binance_demo import SCALE, apply_event, load_snapshot
from depth_sync import Decision, UpdateRange

SYMBOL = "BTCUSDT"
STREAM_URL = "wss://data-stream.binance.vision/ws/btcusdt@depth"
SNAPSHOT_URL = (
    "https://data-api.binance.vision/api/v3/depth?symbol=BTCUSDT&limit=5000"
)


class Resync(Exception):
    """The current feed session can no longer be used."""


def fetch_snapshot() -> dict:
    try:
        with urlopen(SNAPSHOT_URL, timeout=10) as response:
            snapshot = json.load(response)
    except HTTPError as error:
        if 400 <= error.code < 500:
            raise RuntimeError(f"Snapshot request rejected: HTTP {error.code}") from error
        raise

    snapshot_id = snapshot["lastUpdateId"]
    if type(snapshot_id) is not int or snapshot_id < 0:
        raise ValueError(f"Invalid snapshot update ID: {snapshot_id!r}")
    return snapshot


async def read_stream(socket, events: asyncio.Queue) -> str:
    reason = "WebSocket closed"
    try:
        async for message in socket:
            payload = json.loads(message)
            if payload.get("e") == "serverShutdown":
                reason = "Binance announced a shutdown"
                break
            if payload.get("e") != "depthUpdate" or payload.get("s") != SYMBOL:
                reason = "Unexpected WebSocket message"
                break
            ids = UpdateRange(payload["U"], payload["u"])
            events.put_nowait((ids, payload["b"], payload["a"]))
    except asyncio.QueueFull:
        reason = "Depth buffer filled before the adapter caught up"
    except (WebSocketException, OSError, ValueError, KeyError) as error:
        reason = f"WebSocket read failed: {error}"

    # Wake a consumer blocked on an empty queue. A full queue is already readable.
    if not events.full():
        events.put_nowait(None)
    return reason


async def next_event(events: asyncio.Queue, reader: asyncio.Task):
    try:
        event = await asyncio.wait_for(events.get(), timeout=15)
    except TimeoutError as error:
        raise Resync("No depth update for 15 seconds") from error
    if reader.done():
        raise Resync(reader.result())
    return event


async def worker_call(worker, command, *args):
    try:
        return await asyncio.wait_for(
            asyncio.to_thread(command, worker, *args), timeout=5
        )
    except (TimeoutError, asyncio.CancelledError) as error:
        # Killing the worker closes its pipes and releases the blocked thread.
        if worker.poll() is None:
            worker.kill()
        if isinstance(error, asyncio.CancelledError):
            raise
        raise RuntimeError("C++ worker command timed out") from error
    except OSError as error:
        raise RuntimeError(f"C++ worker pipe failed: {error}") from error


def decimal_text(scaled: int) -> str:
    whole, fractional = divmod(abs(scaled), SCALE)
    sign = "-" if scaled < 0 else ""
    return f"{sign}{whole}.{fractional:08d}"


def print_quote(last_id: int, reply: str) -> None:
    _, bid, bid_qty, ask, ask_qty = reply.split()
    bid_text = "-" if bid == "-" else f"{decimal_text(int(bid))} x {decimal_text(int(bid_qty))}"
    ask_text = "-" if ask == "-" else f"{decimal_text(int(ask))} x {decimal_text(int(ask_qty))}"
    spread = "-" if "-" in (bid, ask) else decimal_text(int(ask) - int(bid))
    print(
        f"{SYMBOL} id={last_id}  bid={bid_text}  ask={ask_text}  spread={spread}",
        flush=True,
    )


async def run_session(worker, socket, disconnect_after: int | None) -> None:
    events = asyncio.Queue(maxsize=256)
    reader = asyncio.create_task(read_stream(socket, events))
    try:
        event = await next_event(events, reader)
        first_id = event[0].first_id

        for attempt in range(3):
            if attempt:
                await asyncio.sleep(1)
            snapshot = await asyncio.to_thread(fetch_snapshot)
            if reader.done():
                raise Resync(reader.result())
            last_id = snapshot["lastUpdateId"]
            if last_id >= first_id:
                break
        else:
            raise Resync("REST snapshot stayed behind the first stream event")

        await worker_call(worker, load_snapshot, snapshot["bids"], snapshot["asks"])

        live = False
        applied = 0
        latest_reply = None
        last_print = float("-inf")
        clock = asyncio.get_running_loop().time

        while True:
            if reader.done():
                raise Resync(reader.result())

            ids, bids, asks = event
            decision, new_id, reply = await worker_call(
                worker, apply_event, last_id, ids, bids, asks
            )
            if decision == Decision.RESYNC:
                raise Resync(f"GAP: expected {last_id + 1}, got {ids.first_id}")
            if reader.done():
                raise Resync(reader.result())

            if decision == Decision.APPLY:
                last_id = new_id
                applied += 1
                latest_reply = reply

            if not live and latest_reply is not None and events.empty():
                live = True
                print(f"LIVE {SYMBOL} at update {last_id}", flush=True)

            now = clock()
            if live and latest_reply is not None and now - last_print >= 1:
                print_quote(last_id, latest_reply)
                last_print = now

            if live and disconnect_after is not None and applied >= disconnect_after:
                print("TEST: closing WebSocket once to verify reconnect", flush=True)
                return

            event = await next_event(events, reader)
    finally:
        reader.cancel()
        await asyncio.gather(reader, return_exceptions=True)


async def run_live(worker, disconnect_after: int | None) -> None:
    while True:
        if worker.poll() is not None:
            raise RuntimeError(f"C++ worker exited with code {worker.returncode}")
        print(f"SYNCING {SYMBOL}", flush=True)
        try:
            async with connect(STREAM_URL, open_timeout=10, close_timeout=3) as socket:
                await run_session(worker, socket, disconnect_after)
                disconnect_after = None
        except InvalidStatus as error:
            status = error.response.status_code
            if 400 <= status < 500:
                raise RuntimeError(f"WebSocket connection rejected: HTTP {status}") from error
            print(f"RECONNECTING: {error}", flush=True)
        except (Resync, WebSocketException, URLError, OSError) as error:
            print(f"RECONNECTING: {error}", flush=True)
        await asyncio.sleep(2)


def main() -> None:
    parser = argparse.ArgumentParser(description="Live Binance Spot order book")
    parser.add_argument("--worker", type=Path, default=Path("build-demo/raven_book_worker.exe"))
    parser.add_argument("--disconnect-after", type=int, metavar="N")
    args = parser.parse_args()
    if args.disconnect_after is not None and args.disconnect_after < 1:
        parser.error("--disconnect-after must be positive")

    with subprocess.Popen(
        [str(args.worker.resolve())],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        text=True,
        encoding="ascii",
    ) as worker:
        try:
            asyncio.run(run_live(worker, args.disconnect_after))
        except KeyboardInterrupt:
            print("Stopped.", flush=True)
        finally:
            assert worker.stdin is not None
            try:
                worker.stdin.close()
                worker.wait(timeout=5)
            except (BrokenPipeError, subprocess.TimeoutExpired):
                worker.kill()
                worker.wait()


if __name__ == "__main__":
    main()
