"""Tests for the global reductions in pybFoam.parallel."""

import os
import shutil
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest

from pybFoam import parallel, scalarField

WORKERS = Path(__file__).parent / "workers"
CASE = Path(__file__).parent / "parallel_case"


def test_sum_accepts_arrays_lists_and_fields() -> None:
    assert parallel.sum(np.array([1.0, 2.0])) == 3.0
    assert parallel.sum([1.0, 2.0]) == 3.0
    assert parallel.sum(scalarField([1.0, 2.0])) == 3.0


def test_sum_of_empty_field_is_zero() -> None:
    assert parallel.sum(np.array([])) == 0.0


def test_min_and_max() -> None:
    values = np.array([3.0, -1.0, 2.0])
    assert parallel.min(values) == -1.0
    assert parallel.max(values) == 3.0


@pytest.mark.parametrize("function", [parallel.min, parallel.max])
def test_min_and_max_of_empty_field_raise(function) -> None:  # type: ignore[no-untyped-def]
    with pytest.raises(ValueError, match="empty field"):
        function(np.array([]))


def test_weighted_average() -> None:
    assert parallel.weighted_average([10.0, 20.0], [2.0, 3.0]) == 16.0


def test_weighted_average_rejects_zero_weight() -> None:
    with pytest.raises(ZeroDivisionError):
        parallel.weighted_average([1.0, 2.0], [1.0, -1.0])


def test_weighted_average_rejects_size_mismatch() -> None:
    with pytest.raises(ValueError, match="differ in size"):
        parallel.weighted_average([1.0, 2.0], [1.0])


def test_non_1d_input_raises() -> None:
    with pytest.raises(ValueError, match="1D field"):
        parallel.sum(np.zeros((2, 3)))


def run_on_two_processes(tmp_path: Path, worker: Path) -> None:
    shutil.copytree(CASE, tmp_path, dirs_exist_ok=True)
    # The processor directories are git-ignored, so they cannot live in CASE
    for processor in ("processor0", "processor1"):
        (tmp_path / processor / "0").mkdir(parents=True)

    env = {**os.environ, "OMPI_MCA_rmaps_base_oversubscribe": "1"}
    result = subprocess.run(
        ["mpirun", "-np", "2", sys.executable, str(worker)],
        cwd=tmp_path,
        env=env,
        capture_output=True,
        text=True,
        timeout=60,
    )

    assert result.returncode == 0, result.stdout + result.stderr
    assert result.stdout.count("WORKER_OK") == 2, result.stdout + result.stderr


@pytest.mark.skipif(shutil.which("mpirun") is None, reason="mpirun not available")
def test_reductions_across_two_processes(tmp_path: Path) -> None:
    run_on_two_processes(tmp_path, WORKERS / "reductions_worker.py")


@pytest.mark.skipif(shutil.which("mpirun") is None, reason="mpirun not available")
def test_time_from_temporary_arglist_keeps_mpi_running(tmp_path: Path) -> None:
    run_on_two_processes(tmp_path, WORKERS / "time_worker.py")


@pytest.mark.skipif(shutil.which("mpirun") is None, reason="mpirun not available")
def test_select_times_keeps_mpi_running(tmp_path: Path) -> None:
    run_on_two_processes(tmp_path, WORKERS / "select_times_worker.py")
