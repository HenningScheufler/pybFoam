"""Time, the lifetime of its argList, and selectTimes."""

import gc
import subprocess
import sys
from pathlib import Path
from typing import List

import pytest

from pybFoam import Time, argList, selectTimes

CONTROL_DICT = """FoamFile { version 2.0; format ascii; class dictionary; object controlDict; }
application none; startFrom startTime; startTime 0; stopAt endTime; endTime 1;
deltaT 1; writeControl timeStep; writeInterval 1; runTimeModifiable yes;
"""

# With the fileMonitor debug switch OpenFOAM prints the file of every watch it
# adds and removes; a file handler that never saw the watch prints no file name
WATCH_WORKER = """
from pybFoam import Time, argList

time = Time(argList(["app", "-debug-switch", "fileMonitor=1"]))
print("CONSTRUCTED", flush=True)
del time
print("DELETED", flush=True)
"""


@pytest.fixture
def case(tmp_path: Path) -> Path:
    (tmp_path / "system").mkdir()
    (tmp_path / "system" / "controlDict").write_text(CONTROL_DICT)
    return tmp_path


def test_time_keeps_its_arglist_alive(case: Path) -> None:
    events: List[str] = []

    class RecordedArgList(argList):
        def __del__(self) -> None:
            events.append("argList deleted")

    class RecordedTime(Time):
        def __del__(self) -> None:
            events.append("Time deleted")

    time = RecordedTime(RecordedArgList(["app", "-case", str(case)]))
    gc.collect()
    events.append("constructed")
    assert time.value() == 0.0
    del time
    gc.collect()

    assert events == ["constructed", "Time deleted", "argList deleted"]


def test_time_removes_its_watches_from_the_handler_that_added_them(case: Path) -> None:
    """~argList deletes the file handler, so it must run after ~Time."""
    result = subprocess.run(
        [sys.executable, "-c", WATCH_WORKER],
        cwd=case,
        capture_output=True,
        text=True,
        timeout=60,
    )
    output = result.stdout + result.stderr
    assert result.returncode == 0, output

    deletion = result.stdout.split("CONSTRUCTED")[1].split("DELETED")[0]
    removed = [line for line in deletion.splitlines() if "removing watch" in line]
    assert removed, output
    assert all("controlDict" in line for line in removed), output


@pytest.mark.parametrize(
    ("options", "expected"),
    [
        ([], ["0", "1", "2"]),
        (["-latestTime"], ["2"]),
        (["-time", "1:2"], ["1", "2"]),
        (["-noZero"], ["1", "2"]),
    ],
)
def test_select_times_follows_the_options(
    case: Path, options: List[str], expected: List[str]
) -> None:
    for name in ("0", "1", "2"):
        (case / name).mkdir()
    args = argList(["app", "-case", str(case), *options])
    time = Time(args)

    assert [str(instant) for instant in selectTimes(time, args)] == expected
    assert time.timeName() == expected[0]


def test_select_times_rejects_a_list_of_strings(case: Path) -> None:
    """A list would need a second argList, which breaks the running Time."""
    time = Time(argList(["app", "-case", str(case)]))
    with pytest.raises(TypeError):
        selectTimes(time, ["app"])  # type: ignore[arg-type]
