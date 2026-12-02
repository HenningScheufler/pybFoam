from pathlib import Path

import pytest

from pybFoam import Pattern, Word, dictionary, vector


def entry_text(text: str) -> Word:
    """A value that dictionary.set stores as the entry text `text`, for entries such as
    `Gauss linear` (several tokens) or `"quoted text"` (a string) that no typed setter makes.
    set builds a primitiveEntry by writing the value out and re-reading it as tokens."""
    return Word(text)


def solver_dict(solver: str) -> dictionary:
    sub = dictionary()
    sub.set("solver", Word(solver))
    return sub


@pytest.fixture
def d() -> dictionary:
    d = dictionary()
    d.set("nCorr", 2)
    d.set("tol", 1e-06)
    d.set("solver", Word("PCG"))
    d.set("name", entry_text('"quoted text"'))
    d.set("switch", Word("no"))
    d.set("scheme", entry_text("Gauss linear"))
    d.set("point", vector(0, 0, 0.1))
    d.set("nu", entry_text("[0 2 -1 0 0 0 0] 1e-05"))
    solvers = dictionary()
    solvers.set("p", solver_dict("GAMG"))
    solvers.set(Pattern("(U|k|epsilon)"), solver_dict("smoothSolver"))
    d.set("solvers", solvers)
    return d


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


def test_pattern_compares_and_prints_as_its_regex() -> None:
    assert Pattern("(U|k)") == "(U|k)"
    assert Pattern("(U|k)") == Pattern("(U|k)")
    assert Pattern("(U|k)") != Pattern("U.*")
    assert str(Pattern("(U|k)")) == "(U|k)"
    assert repr(Pattern("(U|k)")) == "Pattern('(U|k)')"
    assert hash(Pattern("(U|k)")) == hash("(U|k)")


def test_set_with_pattern_adds_regex_key() -> None:
    d = dictionary()
    d.set(Pattern("(a|b)"), Word("x"))
    assert d.toc().list() == ["(a|b)"]
    assert d.isPattern("(a|b)")
    assert d.get[str]("b") == "x"


def test_pattern_addresses_regex_entry(d: dictionary) -> None:
    solvers = d.subDict("solvers")
    assert solvers.found(Pattern("(U|k|epsilon)"))
    assert solvers.isDict(Pattern("(U|k|epsilon)"))
    assert solvers.entryType(Pattern("(U|k|epsilon)")) == "dict"
    assert solvers.subDict(Pattern("(U|k|epsilon)")).get[str]("solver") == "smoothSolver"
    assert not solvers.found(Pattern("p"))


def test_pattern_reads_regex_stream_entry() -> None:
    d = dictionary()
    d.set(Pattern("(a|b)"), 2.0)
    assert d.get[float](Pattern("(a|b)")) == 2.0
    assert d.getOrDefault[float](Pattern("(c|d)"), 1.0) == 1.0


def write_and_read(d: dictionary, path: Path) -> tuple[str, dictionary]:
    """The text d writes to path, and the dictionary read back from it."""
    d.write(str(path))
    return path.read_text(), dictionary.read(str(path))


@pytest.mark.parametrize(("pattern", "matches"), [("(U|k)", ["U", "k"]), ("U.*", ["U", "Ux"])])
@pytest.mark.parametrize("method", ["set", "add"])
def test_pattern_scalar_key_is_written_and_read_back_as_regex(
    tmp_path: Path, method: str, pattern: str, matches: list[str]
) -> None:
    d = dictionary()
    getattr(d, method)(Pattern(pattern), 0.7)
    text, read_back = write_and_read(d, tmp_path / "dict")
    assert f'"{pattern}"' in text
    assert read_back.isPattern(pattern)
    for key in matches:
        assert read_back.get[float](key) == 0.7


def test_pattern_sub_dict_or_add_adds_regex_sub_dict(tmp_path: Path) -> None:
    d = dictionary()
    d.subDictOrAdd(Pattern("(V|W)")).set("solver", Word("PCG"))
    assert d.isPattern("(V|W)")
    assert d.subDictOrAdd(Pattern("(V|W)")).get[str]("solver") == "PCG"
    text, read_back = write_and_read(d, tmp_path / "dict")
    assert '"(V|W)"' in text
    assert read_back.subDict("W").get[str]("solver") == "PCG"


def test_pattern_sub_dict_or_add_on_stream_entry_raises_type_error() -> None:
    d = dictionary()
    d.set(Pattern("(V|W)"), 0.7)
    with pytest.raises(TypeError):
        d.subDictOrAdd(Pattern("(V|W)"))


@pytest.fixture
def regex_file(tmp_path: Path) -> dictionary:
    """A dictionary read back from a file with the regex entries "(U|k)" 0.7 and
    "(V|W)" { solver PCG; }"""
    d = dictionary()
    d.set(Pattern("(U|k)"), 0.7)
    d.set(Pattern("(V|W)"), solver_dict("PCG"))
    text, read_back = write_and_read(d, tmp_path / "dict")
    assert '"(U|k)"' in text
    assert '"(V|W)"' in text
    return read_back


def test_pattern_finds_regex_entries_read_from_file(regex_file: dictionary) -> None:
    assert regex_file.found(Pattern("(U|k)"))
    assert regex_file.isPattern(Pattern("(U|k)"))
    assert not regex_file.isDict(Pattern("(U|k)"))
    assert regex_file.isDict(Pattern("(V|W)"))
    assert regex_file.entryType(Pattern("(U|k)")) == "scalar"
    assert regex_file.entryType(Pattern("(V|W)")) == "dict"
    assert not regex_file.found(Pattern("U"))


def test_pattern_reads_regex_entries_read_from_file(regex_file: dictionary) -> None:
    assert regex_file.get[float](Pattern("(U|k)")) == 0.7
    assert regex_file.getOrDefault[float](Pattern("(U|k)"), 1.0) == 0.7
    assert regex_file.subDict(Pattern("(V|W)")).get[str]("solver") == "PCG"
    assert regex_file.subDictOrAdd(Pattern("(V|W)")).get[str]("solver") == "PCG"
    assert regex_file.get[float]("k") == 0.7
    assert regex_file.subDict("W").get[str]("solver") == "PCG"


def test_pattern_removes_regex_entry_read_from_file(regex_file: dictionary) -> None:
    assert regex_file.remove(Pattern("(U|k)"))
    assert not regex_file.found("k")
    assert not regex_file.remove(Pattern("(U|k)"))


def test_pattern_does_not_name_a_literal_entry() -> None:
    d = dictionary()
    d.set("U.*", 0.7)
    assert not d.found(Pattern("U.*"))
    assert d.getOrDefault[float](Pattern("U.*"), 1.0) == 1.0
    assert not d.remove(Pattern("U.*"))
    with pytest.raises(KeyError):
        d.get[float](Pattern("U.*"))


@pytest.mark.parametrize("method", ["set", "add"])
def test_str_key_with_regex_characters_stays_literal(tmp_path: Path, method: str) -> None:
    d = dictionary()
    getattr(d, method)("U.*", 0.7)
    assert not d.isPattern("U.*")
    text, read_back = write_and_read(d, tmp_path / "dict")
    assert '"U.*"' not in text
    assert read_back.get[float]("U.*") == 0.7
    assert not read_back.found("U")


@pytest.fixture
def literal_file(tmp_path: Path) -> dictionary:
    """A dictionary read back from a file with the literal entries U.* 0.7 and
    V.* { solver PCG; }, set through str keys"""
    d = dictionary()
    d.set("U.*", 0.7)
    d.subDictOrAdd("V.*").set("solver", Word("PCG"))
    text, read_back = write_and_read(d, tmp_path / "dict")
    assert '"' not in text.split("*/", 1)[1]
    return read_back


def test_str_key_with_regex_characters_reads_literal_entry(literal_file: dictionary) -> None:
    assert not literal_file.isPattern("U.*")
    assert not literal_file.isPattern("V.*")
    assert literal_file.found("U.*")
    assert not literal_file.found("U")
    assert literal_file.isDict("V.*")
    assert not literal_file.isDict("Vx")
    assert literal_file.entryType("U.*") == "scalar"
    assert literal_file.get[float]("U.*") == 0.7
    assert literal_file.getOrDefault[float]("Ux", 1.0) == 1.0
    assert literal_file.subDict("V.*").get[str]("solver") == "PCG"
    assert literal_file.subDictOrAdd("V.*").get[str]("solver") == "PCG"
    assert literal_file.remove("U.*")
    assert literal_file.toc().list() == ["V.*"]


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
