import unittest

from depth_sync import Decision, UpdateRange, classify_update, find_snapshot_bridge

class DepthSyncTests(unittest.TestCase):
    def test_classify_update(self):
        cases = [
            (98, 100, Decision.SKIP),
            (101, 103, Decision.APPLY),
            (99, 103, Decision.APPLY),
            (102, 104, Decision.RESYNC),
        ]

        for first_id, last_id, expected in cases:
            with self.subTest(first_id=first_id, last_id=last_id):
                update = UpdateRange(first_id, last_id)
                self.assertEqual(classify_update(100, update), expected)

    def test_bridge_skips_events_already_in_snapshot(self):
        buffered = [UpdateRange(95, 98), UpdateRange(99, 100), UpdateRange(100, 103)]
        self.assertEqual(find_snapshot_bridge(100, buffered), (Decision.APPLY, 2))

    def test_bridge_waits_for_a_newer_event(self):
        for buffered in ([], [UpdateRange(99, 100)]):
            with self.subTest(buffered=buffered):
                self.assertEqual(find_snapshot_bridge(100, buffered), (Decision.WAIT, None))

    def test_bridge_reports_gap_at_first_newer_event(self):
        buffered = [UpdateRange(99, 100), UpdateRange(102, 104)]
        self.assertEqual(find_snapshot_bridge(100, buffered), (Decision.RESYNC, 1))

    def test_invalid_update_range(self):
        for first_id, last_id in ((104, 102), (-1, 100), ("99", 100), (True, 100)):
            with self.subTest(first_id=first_id, last_id=last_id):
                with self.assertRaises(ValueError):
                    UpdateRange(first_id, last_id)

if __name__ == "__main__":
    unittest.main()
