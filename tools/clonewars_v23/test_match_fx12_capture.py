"""Synthetic identity/lag controls; no game, device or actual capture required."""
import numpy as np
from match_fx12_capture import strongest_match, repeated_matches
from fit_fx12_capture import fit


def main() -> None:
    rate = 4000
    rng = np.random.default_rng(119)
    reference = rng.normal(0, 1, (1600, 1))
    capture = rng.normal(0, .05, (12000, 2))
    capture[2800:4400, 1] += reference[:, 0] * .2
    result = strongest_match(capture, reference, rate)
    assert result["absoluteCorrelation"] > .95 and result["offsetSeconds"] == .7
    assert result["captureChannel"] == 1
    projection = fit(capture, reference, .7, rate)
    assert abs(projection["fitGainLinear"] - .2) < .01
    assert 11 < projection["projectedToResidualDb"] < 13
    # Equal-energy unrelated audio must not pass as an identity match.
    distractor = rng.normal(0, 1, reference.shape)
    distractor *= np.linalg.norm(reference) / np.linalg.norm(distractor)
    assert strongest_match(capture, distractor, rate)["absoluteCorrelation"] < .15
    assert strongest_match(capture, reference[::-1], rate)["absoluteCorrelation"] < .15
    assert strongest_match(np.zeros_like(capture), reference, rate)["absoluteCorrelation"] == 0
    capture[7600:9200, 1] += reference[:, 0] * .2
    repeats = repeated_matches(capture, reference, rate, 1, 0)
    assert [row["offsetSeconds"] for row in repeats] == [.7, 1.9]
    print("PASS source matching: known-lag mixed stereo source, equal-energy distractor, reversed control, silence")


if __name__ == "__main__":
    main()
