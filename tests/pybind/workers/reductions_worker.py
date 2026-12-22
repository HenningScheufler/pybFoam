import numpy as np

from pybFoam import Pstream, argList, parallel

args = argList(["parallel_worker", "-parallel"])
assert Pstream.nProcs() == 2

# Process 0 holds no values, process 1 holds all of them
rank = Pstream.myProcNo()
values = np.array([] if rank == 0 else [10.0, 20.0])
weights = np.array([] if rank == 0 else [2.0, 3.0])

assert parallel.sum(weights) == 5.0
assert parallel.min(values) == 10.0
assert parallel.max(values) == 20.0
assert parallel.weighted_average(values, weights) == 16.0

# Reductions must also see values that only exist on process 0
local = np.array([1.0, 7.0] if rank == 0 else [3.0])
assert parallel.sum(local) == 11.0
assert parallel.min(local) == 1.0
assert parallel.max(local) == 7.0
print("WORKER_OK", flush=True)
