from pathlib import Path

import pytest

from pybFoam import Word, dictionary

DICT_TEXT = """
FoamFile
{
    version     2.0;
    format      ascii;
    class       dictionary;
    object      introspection;
}

nCorr       2;
tol         1e-06;
solver      PCG;
name        "quoted text";
switch      no;
scheme      Gauss linear;
point       (0 0 0.1);
nu          [0 2 -1 0 0 0 0] 1e-05;
solvers
{
    p
    {
        solver  GAMG;
    }
    "(U|k|epsilon)"
    {
        solver  smoothSolver;
    }
}
"""


@pytest.fixture
def d(tmp_path: Path) -> dictionary:
    path = tmp_path / "introspection"
    path.write_text(DICT_TEXT)
    return dictionary.read(str(path))


@pytest.mark.parametrize(
    ("key", "expected"),
    [
        ("nCorr", "label"),
        ("tol", "scalar"),
        ("solver", "word"),
        ("name", "string"),
        ("switch", "word"),
        ("scheme", "list"),
        ("point", "list"),
        ("nu", "list"),
        ("solvers", "dict"),
    ],
)
def test_entry_type_names_the_kind_of_entry(d: dictionary, key: str, expected: str) -> None:
    assert d.entryType(key) == expected


def test_entry_type_follows_regex_keys(d: dictionary) -> None:
    assert d.subDict("solvers").entryType("k") == "dict"


def test_entry_type_missing_key_raises_key_error(d: dictionary) -> None:
    with pytest.raises(KeyError):
        d.entryType("missing")


def test_entry_type_of_bool_set_from_python(d: dictionary) -> None:
    d.set("flag", True)
    assert d.get[bool]("flag") is True


def test_is_pattern_tells_regex_keys_from_literal_keys(d: dictionary) -> None:
    solvers = d.subDict("solvers")
    assert solvers.toc().list() == ["p", "(U|k|epsilon)"]
    assert solvers.isPattern("(U|k|epsilon)")
    assert not solvers.isPattern("p")


def test_is_pattern_missing_key_raises_key_error(d: dictionary) -> None:
    with pytest.raises(KeyError):
        d.isPattern("k")


def test_set_with_quoted_key_adds_regex_key() -> None:
    d = dictionary()
    d.set('"(a|b)"', Word("x"))
    assert d.toc().list() == ["(a|b)"]
    assert d.isPattern("(a|b)")
    assert d.get[str]("b") == "x"


def test_quoted_key_addresses_regex_entry(d: dictionary) -> None:
    solvers = d.subDict("solvers")
    assert solvers.found('"(U|k|epsilon)"')
    assert solvers.isDict('"(U|k|epsilon)"')
    assert solvers.entryType('"(U|k|epsilon)"') == "dict"
    assert solvers.subDict('"(U|k|epsilon)"').get[str]("solver") == "smoothSolver"
    assert not solvers.found('"p"')


def test_quoted_key_reads_regex_stream_entry() -> None:
    d = dictionary()
    d.set('"(a|b)"', 2.0)
    assert d.get[float]('"(a|b)"') == 2.0
    assert d.getOrDefault[float]('"(c|d)"', 1.0) == 1.0


@pytest.mark.parametrize(
    ("key", "typ"),
    [("solver", int), ("solver", float), ("solver", bool), ("scheme", Word)],
)
def test_get_wrong_type_raises_type_error(d: dictionary, key: str, typ: type) -> None:
    with pytest.raises(TypeError):
        d.get[typ](key)


def test_get_or_default_wrong_type_raises_type_error(d: dictionary) -> None:
    with pytest.raises(TypeError):
        d.getOrDefault[int]("solver", 1)


def test_get_str_on_sub_dict_raises_type_error(d: dictionary) -> None:
    with pytest.raises(TypeError):
        d.get[str]("solvers")


def test_get_str_returns_entry_text(d: dictionary) -> None:
    assert d.get[str]("scheme") == "Gauss linear"


def test_get_word_wrong_type_raises_type_error(d: dictionary) -> None:
    with pytest.raises(TypeError):
        d.get_scalar("solver")


def test_sub_dict_on_stream_entry_raises_type_error(d: dictionary) -> None:
    with pytest.raises(TypeError):
        d.subDict("solver")


def test_sub_dict_missing_key_raises_key_error(d: dictionary) -> None:
    with pytest.raises(KeyError):
        d.subDict("missing")


def test_get_int_on_non_integral_scalar_raises_type_error() -> None:
    d = dictionary()
    d.set("x", 1.5)
    with pytest.raises(TypeError):
        d.get[int]("x")


def test_get_reads_typed_values(d: dictionary) -> None:
    assert d.get[int]("nCorr") == 2
    assert d.get[float]("tol") == 1e-06
    assert d.get[bool]("switch") is False


def test_failed_read_leaves_dictionary_usable(d: dictionary) -> None:
    with pytest.raises(TypeError):
        d.get[int]("solver")
    assert d.get[int]("nCorr") == 2
