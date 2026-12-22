import numpy as np

from pybFoam import Time, argList, parallel, selectTimes

args = argList(["parallel_worker", "-parallel", "-latestTime"])
time = Time(args)
assert len(selectTimes(time, args)) == 1
assert parallel.sum(np.array([1.0])) == 2.0
print("WORKER_OK", flush=True)
