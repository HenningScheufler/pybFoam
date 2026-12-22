from pybFoam import Time, argList

# With the fileMonitor debug switch OpenFOAM prints the file of every watch it
# adds and removes; a file handler that never saw the watch prints no file name
time = Time(argList(["app", "-debug-switch", "fileMonitor=1"]))
print("CONSTRUCTED", flush=True)
del time
print("DELETED", flush=True)
