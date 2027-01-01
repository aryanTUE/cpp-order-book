from dataclasses import dataclass
from enum import Enum, auto
from typing import Iterable

class Decision(Enum):
    SKIP = auto()
    APPLY = auto()
    RESYNC = auto()
    WAIT = auto()

@dataclass(frozen=True)
class UpdateRange:
    first_id: int # Binance U
    last_id: int # Binance u

    def __post_init__(self) -> None:
        if type(self.first_id) is not int or type(self.last_id) is not int:
            raise ValueError("Update IDs must be integers")
        if not 0 <= self.first_id <= self.last_id:
            raise ValueError("Invalid update ID range")

def classify_update(last_applied_id: int, update: UpdateRange) -> Decision:
    if update.last_id <= last_applied_id:
        return Decision.SKIP
    if update.first_id > last_applied_id + 1:
        return Decision.RESYNC
    return Decision.APPLY

def find_snapshot_bridge(snapshot_id: int, buffered: Iterable[UpdateRange]) -> tuple[Decision, int | None]:
    """Return the decision and index of the first event newer than the snapshot."""

    for index, update in enumerate(buffered):
        decision = classify_update(snapshot_id, update)
        if decision != Decision.SKIP:
            return decision, index

    return Decision.WAIT, None
