import numpy as np

from pybFoam import Time, argList, parallel

# The argList is a temporary: MPI must stay up for as long as the Time is used
time = Time(argList(["parallel_worker", "-parallel"]))
assert parallel.sum(np.array([1.0])) == 2.0
del time
print("WORKER_OK", flush=True)
