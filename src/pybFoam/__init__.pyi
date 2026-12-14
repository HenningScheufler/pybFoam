from pybFoam import (
    examples as examples,
    fvc as fvc,
    fvm as fvm,
    meshing as meshing,
    multiphase as multiphase,
    pybFoam_core as pybFoam_core,
    runTimeTables as runTimeTables,
    sampling_bindings as sampling_bindings,
    thermo as thermo,
    turbulence as turbulence
)
from pybFoam.examples import (
    clone_example as clone_example,
    examples_root as examples_root,
    pyvista_read as pyvista_read
)
from pybFoam.pybFoam_core import (
    DictionaryGetOrDefaultProxy as DictionaryGetOrDefaultProxy,
    DictionaryGetProxy as DictionaryGetProxy,
    IOMRFZoneList as IOMRFZoneList,
    IOobject as IOobject,
    Info as Info,
    Pattern as Pattern,
    Pstream as Pstream,
    SolverScalarPerformance as SolverScalarPerformance,
    SolverSymmTensorPerformance as SolverSymmTensorPerformance,
    SolverTensorPerformance as SolverTensorPerformance,
    SolverVectorPerformance as SolverVectorPerformance,
    String as String,
    SymmTensorInt as SymmTensorInt,
    T as T,
    TensorInt as TensorInt,
    Time as Time,
    VectorInt as VectorInt,
    Word as Word,
    adjustPhi as adjustPhi,
    argList as argList,
    boolList as boolList,
    bound as bound,
    cbrt as cbrt,
    computeCFLNumber as computeCFLNumber,
    computeContinuityErrors as computeContinuityErrors,
    constrainHbyA as constrainHbyA,
    constrainPressure as constrainPressure,
    correctUphiBCs as correctUphiBCs,
    cos as cos,
    createMesh as createMesh,
    createPhi as createPhi,
    dev2 as dev2,
    devTwoSymm as devTwoSymm,
    dictionary as dictionary,
    dimensionSet as dimensionSet,
    dimensionedScalar as dimensionedScalar,
    dimensionedSymmTensor as dimensionedSymmTensor,
    dimensionedTensor as dimensionedTensor,
    dimensionedVector as dimensionedVector,
    doubleInner as doubleInner,
    dynamicFvMesh as dynamicFvMesh,
    entry as entry,
    exp as exp,
    fileName as fileName,
    fvMesh as fvMesh,
    fvOptions as fvOptions,
    fvPatchScalarField as fvPatchScalarField,
    fvPatchSymmTensorField as fvPatchSymmTensorField,
    fvPatchTensorField as fvPatchTensorField,
    fvPatchVectorField as fvPatchVectorField,
    fvScalarMatrix as fvScalarMatrix,
    fvSymmTensorMatrix as fvSymmTensorMatrix,
    fvTensorMatrix as fvTensorMatrix,
    fvVectorMatrix as fvVectorMatrix,
    fvsPatchScalarField as fvsPatchScalarField,
    fvsPatchSymmTensorField as fvsPatchSymmTensorField,
    fvsPatchTensorField as fvsPatchTensorField,
    fvsPatchVectorField as fvsPatchVectorField,
    gMax as gMax,
    gMin as gMin,
    getRefCellValue as getRefCellValue,
    instant as instant,
    instantList as instantList,
    keyType as keyType,
    labelList as labelList,
    log as log,
    log10 as log10,
    mag as mag,
    magSqr as magSqr,
    max as max,
    min as min,
    mules as mules,
    nearWallDist as nearWallDist,
    nearWallDistNoSearch as nearWallDistNoSearch,
    neg as neg,
    pimpleControl as pimpleControl,
    pisoControl as pisoControl,
    pointMesh as pointMesh,
    pointPatchScalarField as pointPatchScalarField,
    pointPatchVectorField as pointPatchVectorField,
    pointScalarField as pointScalarField,
    pointVectorField as pointVectorField,
    polyBoundaryMesh as polyBoundaryMesh,
    polyMesh as polyMesh,
    polyPatch as polyPatch,
    pos as pos,
    pos0 as pos0,
    pow as pow,
    pow3 as pow3,
    pow6 as pow6,
    scalarField as scalarField,
    selectTimes as selectTimes,
    setRefCell as setRefCell,
    setRefCellInfo as setRefCellInfo,
    sign as sign,
    simpleControl as simpleControl,
    sin as sin,
    skew as skew,
    solve as solve,
    sqr as sqr,
    sqrt as sqrt,
    sum as sum,
    surfaceScalarField as surfaceScalarField,
    surfaceSymmTensorField as surfaceSymmTensorField,
    surfaceTensorField as surfaceTensorField,
    surfaceVectorField as surfaceVectorField,
    symm as symm,
    symmTensor as symmTensor,
    symmTensorField as symmTensorField,
    tan as tan,
    tensor as tensor,
    tensorField as tensorField,
    tmp_fvScalarMatrix as tmp_fvScalarMatrix,
    tmp_fvSymmTensorMatrix as tmp_fvSymmTensorMatrix,
    tmp_fvTensorMatrix as tmp_fvTensorMatrix,
    tmp_fvVectorMatrix as tmp_fvVectorMatrix,
    tmp_pointScalarField as tmp_pointScalarField,
    tmp_pointVectorField as tmp_pointVectorField,
    tmp_scalarField as tmp_scalarField,
    tmp_surfaceScalarField as tmp_surfaceScalarField,
    tmp_surfaceSymmTensorField as tmp_surfaceSymmTensorField,
    tmp_surfaceTensorField as tmp_surfaceTensorField,
    tmp_surfaceVectorField as tmp_surfaceVectorField,
    tmp_symmTensorField as tmp_symmTensorField,
    tmp_tensorField as tmp_tensorField,
    tmp_vectorField as tmp_vectorField,
    tmp_volScalarField as tmp_volScalarField,
    tmp_volSymmTensorField as tmp_volSymmTensorField,
    tmp_volTensorField as tmp_volTensorField,
    tmp_volVectorField as tmp_volVectorField,
    uniformDimensionedScalarField as uniformDimensionedScalarField,
    uniformDimensionedVectorField as uniformDimensionedVectorField,
    vector as vector,
    vectorField as vectorField,
    volScalarField as volScalarField,
    volSymmTensorField as volSymmTensorField,
    volTensorField as volTensorField,
    volVectorField as volVectorField,
    wallDist as wallDist,
    wordList as wordList,
    write as write,
    write_precision as write_precision
)


GREAT: float = 1000000000000000.0

SMALL: float = 1e-15

VSMALL: float = 1e-300

dimAcceleration: pybFoam_core.dimensionSet = ...

dimArea: pybFoam_core.dimensionSet = ...

dimCurrent: pybFoam_core.dimensionSet = ...

dimDensity: pybFoam_core.dimensionSet = ...

dimEnergy: pybFoam_core.dimensionSet = ...

dimForce: pybFoam_core.dimensionSet = ...

dimLength: pybFoam_core.dimensionSet = ...

dimless: pybFoam_core.dimensionSet = ...

dimLuminousIntensity: pybFoam_core.dimensionSet = ...

dimMass: pybFoam_core.dimensionSet = ...

dimMoles: pybFoam_core.dimensionSet = ...

dimPower: pybFoam_core.dimensionSet = ...

dimPressure: pybFoam_core.dimensionSet = ...

dimTemperature: pybFoam_core.dimensionSet = ...

dimTime: pybFoam_core.dimensionSet = ...

dimVelocity: pybFoam_core.dimensionSet = ...

dimViscosity: pybFoam_core.dimensionSet = ...

__all__: list[str] = ['DictionaryGetOrDefaultProxy', 'DictionaryGetProxy', 'Info', 'GREAT', 'SMALL', 'VSMALL', 'IOobject', 'Pstream', 'Time', 'Word', 'Pattern', 'String', 'argList', 'dictionary', 'entry', 'fileName', 'instant', 'instantList', 'keyType', 'dynamicFvMesh', 'fvMesh', 'polyBoundaryMesh', 'polyMesh', 'polyPatch', 'pointMesh', 'SolverScalarPerformance', 'SolverSymmTensorPerformance', 'SolverTensorPerformance', 'SolverVectorPerformance', 'SymmTensorInt', 'TensorInt', 'VectorInt', 'boolList', 'labelList', 'wordList', 'symmTensor', 'tensor', 'vector', 'scalarField', 'symmTensorField', 'tensorField', 'vectorField', 'volScalarField', 'volSymmTensorField', 'volTensorField', 'volVectorField', 'surfaceScalarField', 'surfaceSymmTensorField', 'surfaceTensorField', 'surfaceVectorField', 'pointScalarField', 'pointVectorField', 'fvPatchScalarField', 'fvPatchVectorField', 'fvPatchTensorField', 'fvPatchSymmTensorField', 'fvsPatchScalarField', 'fvsPatchVectorField', 'fvsPatchTensorField', 'fvsPatchSymmTensorField', 'pointPatchScalarField', 'pointPatchVectorField', 'uniformDimensionedScalarField', 'uniformDimensionedVectorField', 'tmp_scalarField', 'tmp_symmTensorField', 'tmp_tensorField', 'tmp_vectorField', 'tmp_volScalarField', 'tmp_volSymmTensorField', 'tmp_volTensorField', 'tmp_volVectorField', 'tmp_surfaceScalarField', 'tmp_surfaceSymmTensorField', 'tmp_surfaceTensorField', 'tmp_surfaceVectorField', 'tmp_pointScalarField', 'tmp_pointVectorField', 'fvScalarMatrix', 'fvSymmTensorMatrix', 'fvTensorMatrix', 'fvVectorMatrix', 'tmp_fvScalarMatrix', 'tmp_fvSymmTensorMatrix', 'tmp_fvTensorMatrix', 'tmp_fvVectorMatrix', 'dimensionedScalar', 'dimensionedSymmTensor', 'dimensionedTensor', 'dimensionedVector', 'dimensionSet', 'dimAcceleration', 'dimArea', 'dimCurrent', 'dimDensity', 'dimEnergy', 'dimForce', 'dimLength', 'dimless', 'dimLuminousIntensity', 'dimMass', 'dimMoles', 'dimPower', 'dimPressure', 'dimTemperature', 'dimTime', 'dimVelocity', 'dimViscosity', 'pimpleControl', 'pisoControl', 'simpleControl', 'correctUphiBCs', 'IOMRFZoneList', 'adjustPhi', 'bound', 'computeCFLNumber', 'computeContinuityErrors', 'constrainHbyA', 'constrainPressure', 'createMesh', 'createPhi', 'fvOptions', 'mag', 'nearWallDist', 'nearWallDistNoSearch', 'getRefCellValue', 'selectTimes', 'setRefCell', 'setRefCellInfo', 'solve', 'sum', 'wallDist', 'write', 'write_precision', 'T', 'dev2', 'devTwoSymm', 'doubleInner', 'cos', 'magSqr', 'max', 'min', 'pow', 'pow3', 'pow6', 'sin', 'skew', 'sqr', 'sqrt', 'symm', 'cbrt', 'cos', 'exp', 'log', 'log10', 'gMax', 'gMin', 'neg', 'pos', 'pos0', 'sign', 'sin', 'tan', 'fvc', 'fvm', 'meshing', 'multiphase', 'mules', 'runTimeTables', 'sampling_bindings', 'thermo', 'turbulence', 'clone_example', 'examples_root', 'pyvista_read', '__version__']
