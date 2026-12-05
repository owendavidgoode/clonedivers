"""Negative controls for the bounded saved-log checklist; no game access."""
from pathlib import Path
import tempfile
import unittest

from audit_dec04_acceptance import audit


class AcceptanceTests(unittest.TestCase):
    def test_explicit_raw_descriptors_never_qualify_living_composition(self) -> None:
        text = "00:00:00.000 CHAOS_INIT: version=0.5.35\n"
        for second in range(0, 601, 15):
            text += f"00:{second // 60:02d}:{second % 60:02d}.000 CHAOS_POPULATION_TARGET: native=Bugs bots=100 squids=100 bugs=800 walking_ai=1000 count_basis=raw_valid_em_descriptors health_filtered=0\n"
        report = self.report(text, 11, expected_version="0.5.35", normal_clone_wars=True)
        self.assertEqual(report["gates"]["rawDescriptorComposition"], "pass")
        self.assertEqual(report["gates"]["primaryComposition"], "living_health_audit_required")
        self.assertFalse(report["releaseQualified"])

    def report(self, text: str, difficulty: int = 12, **options) -> dict:
        with tempfile.TemporaryDirectory(prefix="clonedivers-log-acceptance-") as root:
            path = Path(root).resolve()
            assert path.is_relative_to(Path(tempfile.gettempdir()).resolve())
            (path / "mod-clonedivers.chaos-invasions.log").write_text(text)
            (path / "modloader.log").write_text("")
            return audit(path, difficulty, 600, **options)

    def test_candidate_identity_requires_an_independent_expectation(self) -> None:
        text = "00:00:00.000 CHAOS_INIT: version=0.5.28\n"
        self.assertEqual(self.report(text)["gates"]["candidateVersion"], "unknown")
        self.assertEqual(self.report(text, expected_version="0.5.27")["gates"]["candidateVersion"], "fail")
        matched = self.report(text, expected_version="0.5.28")
        self.assertEqual(matched["gates"]["candidateVersion"], "pass")
        self.assertEqual(matched["expectedVersion"], "0.5.28")
        self.assertFalse(matched["releaseQualified"])

    def test_normal_composition_needs_explicit_scope_and_sustained_evidence(self) -> None:
        text = "00:00:00.000 CHAOS_INIT: version=0.5.28\n"
        for second in range(0, 601, 15):
            text += f"00:{second // 60:02d}:{second % 60:02d}.000 CHAOS_POPULATION_TARGET: native=Bugs bots=100 squids=100 bugs=800 walking_ai=1000\n"
        self.assertEqual(self.report(text, 11)["gates"]["primaryComposition"], "not_applicable")
        scoped = self.report(text, 11, expected_version="0.5.28", normal_clone_wars=True)
        self.assertEqual(scoped["gates"]["primaryComposition"], "pass")
        self.assertEqual(scoped["gates"]["longPopulationCensus"], "pass")
        self.assertEqual(scoped["gates"]["longTheaterCensus"], "not_applicable")
        self.assertEqual(scoped["gates"]["requestedHeavyRowsObserved"], "insufficient")
        self.assertFalse(scoped["releaseQualified"])

    def test_low_difficulty_scope_does_not_waive_missing_composition(self) -> None:
        report = self.report("00:00:00.000 CHAOS_INIT: version=0.5.28\n", 1,
                             expected_version="0.5.28", normal_clone_wars=True)
        self.assertEqual(report["gates"]["primaryComposition"], "insufficient")
        self.assertEqual(report["gates"]["requestedHeavyRowsObserved"], "not_applicable")

    def test_sparse_census_cannot_pass_long_run(self) -> None:
        text = "00:00:00.000 CHAOS_INIT: version=0.5.25\n"
        for minute in (0, 5, 10):
            text += f"00:{minute:02d}:00.000 CHAOS_POPULATION_TARGET: native=Bugs bots=100 squids=100 bugs=800 walking_ai=1000\n"
        report = self.report(text)
        self.assertEqual(report["gates"]["longTheaterCensus"], "insufficient")
        self.assertFalse(report["releaseQualified"])

    def test_waiting_is_not_accepted_until_retried(self) -> None:
        line = "00:00:00.000 CHAOS_AIR_PAYLOAD: run=1 friendly=1 profile=6 step=4 kind=explosion type=117 rc="
        report = self.report(line + "3 outcome=waiting\n")
        self.assertEqual(report["gates"]["waitingRecovered"], "unknown")
        self.assertEqual(report["air"]["acceptedProfiles"], [])
        recovered = self.report(line + "3 outcome=waiting\n" + line + "2 outcome=requested_not_impact_proof\n")
        self.assertEqual(recovered["gates"]["waitingRecovered"], "pass")
        self.assertEqual(recovered["air"]["acceptedProfiles"], [6])
        self.assertEqual(recovered["air"]["doneProfiles"], [])
        self.assertFalse(recovered["releaseQualified"])

    def test_expiry_and_near_shedding_are_not_success(self) -> None:
        report = self.report("00:00:00.000 CHAOS_AIR_PAYLOAD_EXPIRED: run=1 remaining=1 age=5.01\n"
                             "00:00:01.000 CHAOS_EMERGENCY_SHED: recycled=2 (>95m) walking_ai_before=660\n")
        self.assertEqual(report["gates"]["waitingRecovered"], "fail")
        self.assertEqual(report["gates"]["nearDeletionObserved"], "fail")

    def test_d1_does_not_qualify_d12(self) -> None:
        report = self.report("00:00:00.000 CHAOS_INIT: version=0.5.25\n", 1)
        self.assertEqual(report["gates"]["longTheaterCensus"], "not_applicable")
        self.assertEqual(report["gates"]["requestedHeavyRowsObserved"], "not_applicable")
        self.assertFalse(report["releaseQualified"])

    def test_replayed_census_cannot_inflate_ratio_evidence(self) -> None:
        text = "00:00:00.000 CHAOS_INIT: version=0.5.25\n"
        for second in (0, 15, 30, 45, 60, 75, 90, 105, 120):
            # Only the final two distinct timestamps meet the requested ratio.
            bugs, other = (800, 100) if second >= 105 else (100, 450)
            line = f"00:{second // 60:02d}:{second % 60:02d}.000 CHAOS_POPULATION_TARGET: native=Bugs bots={other} squids={other} bugs={bugs} walking_ai=1000\n"
            text += line * (100 if second >= 105 else 1)
        report = self.report(text)
        self.assertEqual(report["gates"]["primaryComposition"], "insufficient")
        self.assertEqual(report["population"]["duplicateTimestampRowsExcluded"], 198)

    def test_stable_distinct_censuses_remain_valid(self) -> None:
        text = "00:00:00.000 CHAOS_INIT: version=0.5.25\n"
        for second in range(0, 151, 15):
            text += f"00:{second // 60:02d}:{second % 60:02d}.000 CHAOS_POPULATION_TARGET: native=Bugs bots=100 squids=100 bugs=800 walking_ai=1000\n"
        report = self.report(text)
        self.assertEqual(report["gates"]["primaryComposition"], "pass")
        self.assertEqual(report["gates"]["longTheaterCensus"], "insufficient")

    def test_low_population_continuity_cannot_qualify_sparse_mature_ratios(self) -> None:
        text = "00:00:00.000 CHAOS_INIT: version=0.5.25\n"
        for second in range(0, 151, 15):
            text += f"00:{second // 60:02d}:{second % 60:02d}.000 CHAOS_POPULATION_TARGET: native=Bugs bots=1 squids=1 bugs=8 walking_ai=10\n"
        for minute in (5, 10, 15):
            text += f"00:{minute:02d}:00.000 CHAOS_POPULATION_TARGET: native=Bugs bots=100 squids=100 bugs=800 walking_ai=1000\n"
        report = self.report(text)
        self.assertEqual(report["gates"]["primaryComposition"], "insufficient")
        self.assertEqual(report["population"]["longestContinuousMatureCensusSeconds"], 0)

    def test_interleaved_nonmature_rows_break_mature_continuity(self) -> None:
        text='00:00:00.000 CHAOS_INIT: version=0.5.31\n'
        for second in range(0,631,15):
            bots,squids,bugs=(10,10,80) if second%30==0 else (1,1,8)
            text+=f"00:{second//60:02d}:{second%60:02d}.000 CHAOS_POPULATION_TARGET: native=Bugs bots={bots} squids={squids} bugs={bugs} walking_ai=100\n"
        report=self.report(text,11,expected_version='0.5.31',normal_clone_wars=True)
        self.assertEqual(report['population']['longestContinuousMatureCensusSeconds'],0)
        self.assertEqual(report['gates']['primaryComposition'],'insufficient')


if __name__ == "__main__":
    unittest.main()
