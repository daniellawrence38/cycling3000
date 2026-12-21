"""The committed segment fixtures are what the reference matcher produces."""
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).parent))
import segref  # noqa: E402


def test_fixtures_are_current():
    for name, text in segref.render().items():
        assert (segref.OUT / name).read_text() == text, name


def test_hand_checked_times():
    """1,200 m at a steady speed: the answer needs no matcher."""
    files = segref.render()

    def efforts(name):
        return [tuple(map(int, l.split()[1:])) for l in files[name + ".txt"].splitlines() if l[0] == "E"]
    assert abs(efforts("straight")[0][1] - 1200 / 7.3 * 1000) < 20
    assert abs(efforts("stop")[0][1] - (1200 / 8.0 + 60) * 1000) < 20
    assert [abs(d - 2000 / 9.3 * 1000) < 400 for _, d in efforts("loop")] == [True, True]
