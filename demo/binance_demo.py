import argparse
from pathlib import Path
import re
import subprocess

from depth_sync import Decision, UpdateRange, classify_update

Level = tuple[str, str] # Decimal price and quantity as strings
SCALE = 100_000_000
MAX_INT64 = 2**63 - 1

def scale_decimal(value: str) -> int:
    match = re.fullmatch(r"([0-9]+)(?:\.([0-9]+))?", value)
    if match is None:
        raise ValueError(f"Invalid decimal: {value!r}")

    whole, fractional = match.groups()
    fractional = (fractional or "").rstrip("0")
    if len(fractional) > 8:
        raise ValueError(f"Value needs more than eight decimal places: {value!r}")

    scaled = int(whole) * SCALE + int(fractional.ljust(8, "0"))
    if scaled > MAX_INT64:
        raise ValueError(f"Value exceeds int 64 after scaling: {value!r}")
    return scaled

def send_command(worker: subprocess.Popen[str], rows: list[str]) -> str:
    assert worker.stdin is not None and worker.stdout is not None
    worker.stdin.write("\n".join(rows) + "\n")
    worker.stdin.flush()

    reply = worker.stdout.readline().strip()
    fields = reply.split()
    if len(fields) != 5 or fields[0] != "OK":
        raise RuntimeError(f"Expected an OK reply from the worker, got {reply!r}")
    return reply

def load_snapshot(worker: subprocess.Popen[str], bids: list[Level], asks: list[Level]) -> str:
    rows = [f"SNAPSHOT {len(bids)} {len(asks)}"]
    for price, qty in bids + asks:
        rows.append(f"{scale_decimal(price)} {scale_decimal(qty)}")
    return send_command(worker, rows)

def send_update(worker: subprocess.Popen[str], bids: list[Level], asks: list[Level]) -> str:
    rows = [f"UPDATE {len(bids) + len(asks)}"]
    for side, levels in (("BID", bids), ("ASK", asks)):
        for price, qty in levels:
            rows.append(f"{side} {scale_decimal(price)} {scale_decimal(qty)}")
    return send_command(worker, rows)

def apply_event(worker: subprocess.Popen[str], 
                last_id: int, update: UpdateRange, 
                bids: list[Level], 
                asks: list[Level],
) -> tuple[Decision, int, str | None]:
    decision = classify_update(last_id, update)
    if decision != Decision.APPLY:
        return decision, last_id, None

    reply = send_update(worker, bids, asks)
    return decision, update.last_id, reply

def check(actual, expected) -> None:
    if actual != expected:
        raise RuntimeError(f"Expected {expected!r}, got {actual!r}")

def run_offline(worker: subprocess.Popen[str]) -> None:
    reply = load_snapshot(
        worker, [("100.25", "0.5"), ("100.24", "0.3")], [("100.26", "0.7")]
    )
    check(reply, "OK 10025000000 50000000 10026000000 70000000")
    last_id = 100
    print(f"Snapshot {last_id}: {reply}")

    decision, last_id, reply = apply_event(
        worker, last_id, UpdateRange(101, 103), [("100.25", "0")], []
    )
    after_delete = "OK 10024000000 30000000 10026000000 70000000"
    check((decision, last_id, reply), (Decision.APPLY, 103, after_delete))
    print(f"Applied through {last_id}: {reply}")

    gap = UpdateRange(105, 106)
    result = apply_event(worker, last_id, gap, [("100.25", "0.9")], [])
    check(result, (Decision.RESYNC, 103, None))
    check(send_update(worker, [], []), after_delete)
    print(f"Gap: expected {last_id + 1}, got {gap.first_id}; book unchanged")

    reply = load_snapshot(worker, [("100.23", "0.4")], [("100.27", "0.8")])
    check(reply, "OK 10023000000 40000000 10027000000 80000000")
    last_id = 110
    print(f"Recovered at snapshot {last_id}: {reply}")

def main() -> None:
    parser = argparse.ArgumentParser(description="Run the offline order book demo")
    parser.add_argument(
        "--worker", type=Path, default=Path("build-demo/raven_book_worker.exe")
    )
    args = parser.parse_args()

    with subprocess.Popen(
        [str(args.worker.resolve())],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        text=True,
        encoding="ascii",
    ) as worker:
        try:
            run_offline(worker)
        finally:
            assert worker.stdin is not None
            try:
                worker.stdin.close()
                worker.wait(timeout=5)
            except (BrokenPipeError, subprocess.TimeoutExpired):
                worker.kill()
                worker.wait()

        if worker.returncode != 0:
            raise RuntimeError(f"Worker exited with code {worker.returncode}")

    print("Offline demo passed.")


if __name__ == "__main__":
    main()
