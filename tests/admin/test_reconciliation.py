"""Counterexamples for the host observer only. No Android or journal execution."""
import pathlib
import tempfile
import unittest

from fixture_server import FixtureState, ambiguous_counts, check_reconciliation


class ReconciliationTest(unittest.TestCase):
    def setUp(self):
        private = tempfile.TemporaryDirectory()
        self.addCleanup(private.cleanup)
        self.root = pathlib.Path(private.name)
        self.events = self.root / "admin-action-journal" / "taskAmbiguous"
        self.events.mkdir(parents=True)
        for number, event in enumerate("DPS", 1):
            self.write(number, event, "-" if number == 1 else "opAmbiguous")
        self.state = FixtureState()
        # A single fetch can reach the fixture twice before the browser exits.
        self.state.post_attempts["opAmbiguous"] = 2
        self.state.effect_counts["opAmbiguous"] = 1
        self.lost = ambiguous_counts(self.root, self.state, "DPS")
        self.state.status_reads["opAmbiguous"] = 1
        self.write(4, "O", "opAmbiguous")

    def write(self, number, event, operation):
        (self.events / f"{number:08d}.event").write_bytes(
            f"IBADMIN1\t{number}\t{event}\tOrdinaryTwo\t{operation}\n".encode())

    def test_transport_retry_is_distinct_from_replay(self):
        result = check_reconciliation(self.root, self.state, self.lost)
        self.assertEqual(self.lost["post_count"], 2)
        self.assertEqual(result["ambiguous_journal_dispatch_count"], 1)
        self.assertEqual(result["additional_post_after_reopen"], 0)
        self.state.post_attempts["opAmbiguous"] += 1
        with self.assertRaises(AssertionError):
            check_reconciliation(self.root, self.state, self.lost)

    def test_other_operation_cannot_confirm_this_one(self):
        self.state.status_reads = {"opSuccess": 1}
        with self.assertRaises(AssertionError):
            check_reconciliation(self.root, self.state, self.lost)

    def test_wrong_journal_identity_or_second_dispatch(self):
        for revision, event, operation in ((3, "S", "opSuccess"), (4, "S", "opAmbiguous")):
            with self.subTest(revision=revision), self.assertRaises(AssertionError):
                self.write(revision, event, operation)
                check_reconciliation(self.root, self.state, self.lost)
            self.write(revision, "DPSO"[revision - 1], "opAmbiguous")

    def test_extra_effect_without_extra_request(self):
        self.state.effect_counts["opAmbiguous"] += 1
        with self.assertRaises(AssertionError):
            check_reconciliation(self.root, self.state, self.lost)


if __name__ == "__main__":
    unittest.main()
