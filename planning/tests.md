# Tests

Every test is a GoogleTest **typed test**: it is written once and runs against every implementation in the `Types<...>` list. Test names double as the spec, so a failing name should tell you which rule broke.

## Conventions
- Test config: `BookConfig{min_price = 1, max_price = 200000, tick = 1, expected_levels = 0}`. All test prices lie in this range.
- Each test gets a fresh, empty book (typed-test fixture).
- Helper `Read(book, side)`: returns the whole side as a `std::vector<Level>`, using `top_n` with a buffer of `size(side)`.
- Helper `CheckInvariants(book)`: after any operation sequence, each side is strictly ordered (bids descending, asks ascending), every qty > 0, `size` equals the number of levels read, `best` equals the first level of `top_n`, and `qty_at` matches every level read.
- Run the whole suite in both Debug and Release (the optimiser exposes undefined behaviour that Debug hides). Sanitizers (ASan/UBSan) are generally not available with MinGW GCC; optionally run them under WSL2.

## 1. apply
| ID | Test | What it checks | Why |
|---|---|---|---|
| A1 | InsertIntoEmptySide | `apply(Bid, 100, 5)` gives size 1, `qty_at` 5 | Smallest possible happy path |
| A2 | InsertSeveralLevels | Levels at different prices are all stored | Basic insert |
| A3 | OverwriteReplacesQuantity | `apply(100,5)` then `apply(100,3)` gives qty 3, size still 1 | Quantities are absolute, not deltas (would give 8 or 2 if wrong) |
| A4 | DeleteRemovesLevel | `apply(100,0)` removes it; `qty_at` is 0 | Delete rule |
| A5 | DeleteNonexistentIsNoOp | Deleting an absent price changes nothing (empty side, and side with other levels) | Real feeds delete levels deeper than the snapshot |
| A6 | DeleteThenReinsert | Level can be deleted and added again | Catches stale state after deletion |
| A7 | SamePriceTwiceLastWins | Several `apply` calls on one price in a row: final state is the last one | Duplicate prices within one event |
| A8 | SidesAreIndependent | Bid at 100 does not affect asks, and vice versa | Contract rule |
| A9 | CrossedBookIsStored | Bid 101 and ask 100 are both stored, no error | We deliberately do not check crossing |
| A10 | BoundaryPrices | Levels at `min_price` and `max_price` work | Off-by-one at the edges (matters for array-indexed books) |

## 2. best
| ID | Test | What it checks | Why |
|---|---|---|---|
| B1 | EmptyBestIsNullopt | Both sides of a fresh book return `nullopt` | Empty-book edge case |
| B2 | BestBidIsHighest | Insert 99, 101, 100 gives best bid 101 | Bid ordering |
| B3 | BestAskIsLowest | Insert 101, 99, 100 gives best ask 99 | Ask ordering |
| B4 | InsertBetterPriceBecomesBest | A new, better level replaces the best | Best must update on insert |
| B5 | InsertWorsePriceKeepsBest | A worse level leaves the best unchanged | Best must not change when it shouldn't |
| B6 | DeleteBestPromotesNext | Deleting the best makes the next level best | Case from the notes |
| B7 | DeleteNonBestKeepsBest | Deleting a deeper level leaves the best | Same |
| B8 | DeleteLastLevelGivesNullopt | Delete the only level: `best` is `nullopt`, not the stale price | Edge case that is easily overlooked |
| B9 | ModifyBestUpdatesQty | Changing the best level's qty changes `best().qty` | Best must reflect new quantity |
| B10 | BestSidesAreIndependent | Best bid and best ask are tracked separately | Contract rule |

## 3. size
| ID | Test | What it checks | Why |
|---|---|---|---|
| S1 | EmptySizeIsZero | Fresh book: both sizes 0 | Baseline |
| S2 | SizeCountsDistinctPrices | Updating one price many times counts once | Size = levels, not updates |
| S3 | SizeDropsOnDelete | Size decreases by 1 per real delete | Delete accounting |
| S4 | SizeUnchangedOnOverwrite | Overwrite and no-op delete do not change size | Same |
| S5 | SizeIsPerSide | Bid and ask sizes are separate | Contract rule |

## 4. qty_at
| ID | Test | What it checks | Why |
|---|---|---|---|
| Q1 | AbsentPriceReturnsZero | Unknown price returns 0 (on empty and non-empty side) | Contract rule |
| Q2 | PresentPriceReturnsQty | Returns the stored qty | Basic lookup |
| Q3 | AfterDeleteReturnsZero | Back to 0 after delete | Delete accounting |
| Q4 | WrongSideReturnsZero | A price present on bids returns 0 when asked on asks | Side independence |

## 5. top_n
| ID | Test | What it checks | Why |
|---|---|---|---|
| T1 | BidsDescending | Bids come out highest price first | Ordering |
| T2 | AsksAscending | Asks come out lowest price first | Ordering |
| T3 | BufferSmallerThanSide | Returns `out.size()` levels, and they are the best ones | Top-N use case |
| T4 | BufferEqualsSize | Reads the whole side, count equals `size(side)` | How tests read the full book |
| T5 | BufferLargerThanSide | Returns `size(side)`; slots after the count are left untouched (pre-filled sentinel) | Off-by-N bug trap |
| T6 | EmptySideReturnsZero | Returns 0, writes nothing | Edge case |
| T7 | ZeroSizedBufferReturnsZero | Empty span gives 0, no crash | Edge case |
| T8 | DoesNotModifyBook | Calling `top_n` repeatedly leaves the book unchanged | It is a read |
| T9 | OrderSurvivesMixedUpdates | After a fixed sequence of inserts, overwrites and deletes, the order is still correct | Deterministic version of the random test |

## 6. load_snapshot
| ID | Test | What it checks | Why |
|---|---|---|---|
| L1 | BriefSampleSnapshotThenUpdate | The brief's sample (prices as given, quantities x100): bids (100000,314), (99990,100); asks (100010,500), (100020,1500). Apply bid (100000,520) and ask (100010,0). Final: bids (100000,520), (99990,100); asks (100020,1500) | Sample from the task, end to end |
| L2 | LoadsBothSides | After load, `Read` returns exactly the input, in the same order | Round trip |
| L3 | ReplacesExistingState | Load onto a populated book removes all old levels on both sides | "Discards ALL" rule |
| L4 | EmptySnapshotClears | Loading two empty spans empties the book | Edge case |
| L5 | OneSideEmpty | Empty bids with non-empty asks (and reverse) clears the empty side | Side independence |
| L6 | UpdatesWorkAfterLoad | Insert, overwrite, delete after a load all behave normally | Snapshot-then-stream flow |
| L7 | LoadTwice | Second load fully replaces the first | Resync after a gap |

## 7. Different book sizes
Parameterised over N = 0, 1, 2, 100, 10,000 levels per side.

| ID | Test | What it checks | Why |
|---|---|---|---|
| Z1 | LoadSizeN | Load N levels: size, best, `top_n` and `qty_at` are all right | Requirement: handle different sizes |
| Z2 | GrowThenShrinkToEmpty | Insert N levels with `apply`, delete them all: empty, `best` is `nullopt`; reusable afterwards | Full lifecycle |
| Z3 | InsertionOrderIndependent | Ascending, descending and shuffled insertion give identical books | Ordering must not depend on arrival order |
| Z4 | RepeatedNewBest | Each insert is a new best price, N times | Worst case for array-shifting structures |
| Z5 | DeleteBestRepeatedly | Delete the best until empty, checking the next best each time | Mirrors a benchmark scenario |

## 8. Randomised comparison against a reference model
The reference model lives in the test code and is deliberately naive, such as a `std::vector<Level>` per side with linear scans, so it is too simple to get wrong. It is separate from `MapBook`, so `MapBook` is checked by the same tests as everything else.

Each test uses several fixed seeds (the seed is printed on failure so a run can be reproduced). After every operation, compare `best` and `size` on both sides with the model; every K operations, compare the full contents with `Read` and `qty_at`, and run `CheckInvariants`.

| ID | Test | Workload | Why |
|---|---|---|---|
| R1 | RandomUniform | Prices uniform over the range, qty 0 with probability about 1/3 | General coverage |
| R2 (drop first) | RandomNearTop | Prices clustered near the current best (realistic shape) | Matches real feeds |
| R3 | RandomTinyRange | Only about 10 distinct prices | Many collisions: overwrite and delete of the same level over and over |
| R4 | RandomAfterSnapshot | Random snapshot, then random updates | Snapshot-then-stream flow |
| R5 (drop first) | RandomWithReloads | Occasional `load_snapshot` in the middle of the sequence | Resync behaviour |

## Not tested (preconditions)
Behaviour on negative qty, unsorted or duplicate-price snapshots, and prices outside the config range is undefined by the contract, so it is not tested.
