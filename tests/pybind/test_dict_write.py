import re
import shutil
import subprocess
import warnings
from pathlib import Path
from typing import Any, Iterator

import numpy as np
import pytest

from pybFoam import (
    Pattern,
    String,
    Word,
    dictionary,
    labelList,
    scalarField,
    tensor,
    tensorField,
    vector,
    vectorField,
    wordList,
    write_precision,
)


@pytest.fixture
def no_warnings() -> Iterator[None]:
    """Any warning in the test is an error"""
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        yield


def solver_dict(solver: str) -> dictionary:
    sub = dictionary()
    sub.set("solver", Word(solver))
    return sub


def write_and_read(d: dictionary, path: Path) -> tuple[str, dictionary]:
    """The text d writes to path, and the dictionary read back from it."""
    d.write(str(path))
    return path.read_text(), dictionary.read(str(path))


def written(text: str, key: str, value: str) -> bool:
    """Whether text holds the entry `key value;`"""
    return re.search(rf"^{re.escape(key)}\s+{re.escape(value)};$", text, re.MULTILINE) is not None


# Gap 1: a str key writes only the literal entry


@pytest.fixture
def pattern_block() -> dictionary:
    """A dictionary with the regex block "(U|k)" { solver PCG; }"""
    d = dictionary()
    d.set(Pattern("(U|k)"), solver_dict("PCG"))
    return d


@pytest.mark.parametrize("method", ["set", "add"])
def test_str_key_dict_leaves_matching_pattern_block(
    tmp_path: Path, pattern_block: dictionary, method: str, no_warnings: None
) -> None:
    getattr(pattern_block, method)("k", solver_dict("GAMG"))
    assert pattern_block.keys() == [Pattern("(U|k)"), "k"]
    _, read_back = write_and_read(pattern_block, tmp_path / "dict")
    assert read_back.subDict(Pattern("(U|k)")).get[str]("solver") == "PCG"
    assert read_back.subDict("U").get[str]("solver") == "PCG"
    assert read_back.subDict("k").get[str]("solver") == "GAMG"
    assert not read_back.isPattern("k")


def test_str_key_empty_dict_leaves_matching_pattern_block(pattern_block: dictionary) -> None:
    pattern_block.set("k", dictionary())
    assert pattern_block.subDict(Pattern("(U|k)")).get[str]("solver") == "PCG"
    assert pattern_block.subDict("k").keys() == []


def test_sub_dict_or_add_str_key_adds_literal_next_to_pattern(pattern_block: dictionary) -> None:
    pattern_block.subDictOrAdd("k").set("solver", Word("GAMG"))
    assert pattern_block.keys() == [Pattern("(U|k)"), "k"]
    assert pattern_block.subDict(Pattern("(U|k)")).get[str]("solver") == "PCG"
    assert pattern_block.subDict("k").get[str]("solver") == "GAMG"


def test_set_dict_replaces_literal_dict() -> None:
    d = dictionary()
    d.set("k", solver_dict("PCG"))
    d.set("k", dictionary())
    assert d.subDict("k").keys() == []


def test_set_pattern_replaces_only_the_pattern_entry(pattern_block: dictionary) -> None:
    pattern_block.set("k", 1.0)
    pattern_block.set(Pattern("(U|k)"), 0.7)
    assert pattern_block.get[float]("k") == 1.0
    assert pattern_block.get[float]("U") == 0.7


# Gap 2: int writes a label, bool stays a bool


@pytest.mark.parametrize("method", ["set", "add"])
def test_int_is_written_as_label(tmp_path: Path, method: str) -> None:
    d = dictionary()
    getattr(d, method)("x", 10000000)
    assert d.entryType("x") == "label"
    text, read_back = write_and_read(d, tmp_path / "dict")
    assert written(text, "x", "10000000")
    assert read_back.get[int]("x") == 10000000


@pytest.mark.parametrize("method", ["set", "add"])
@pytest.mark.parametrize(("value", "text"), [(True, "true"), (False, "false")])
def test_bool_is_written_as_bool(tmp_path: Path, method: str, value: bool, text: str) -> None:
    d = dictionary()
    getattr(d, method)("flag", value)
    written_text, read_back = write_and_read(d, tmp_path / "dict")
    assert written(written_text, "flag", text)
    assert read_back.get[bool]("flag") is value


def test_float_stays_scalar() -> None:
    d = dictionary()
    d.set("x", 1.5)
    assert d.entryType("x") == "scalar"
    assert d.get[float]("x") == 1.5


# Gap 3: a str is text read as tokens; Word is one word; String is quoted


def test_str_is_written_as_tokens(tmp_path: Path, no_warnings: None) -> None:
    d = dictionary()
    d.set("div", "Gauss linear")
    d.set("tol", "1e-6")
    assert d.entryType("div") == "list"
    assert d.entryType("tol") == "scalar"
    assert d.get[str]("div") == "Gauss linear"
    text, read_back = write_and_read(d, tmp_path / "dict")
    assert written(text, "div", "Gauss linear")
    assert read_back.get[str]("div") == "Gauss linear"
    assert read_back.get[float]("tol") == 1e-6


@pytest.mark.skipif(shutil.which("foamDictionary") is None, reason="needs foamDictionary")
def test_str_is_read_by_foam_dictionary(tmp_path: Path) -> None:
    d = dictionary()
    d.set("div", "Gauss linear")
    d.set("file", String("a b.stl"))
    d.write(str(tmp_path / "dict"))

    def value(key: str) -> str:
        cmd = ["foamDictionary", "-entry", key, "-value", str(tmp_path / "dict")]
        return subprocess.run(cmd, check=True, capture_output=True, text=True).stdout.strip()

    assert value("div") == "Gauss linear"
    assert value("file") == '"a b.stl"'


@pytest.mark.parametrize("method", ["set", "add"])
def test_string_is_written_quoted(tmp_path: Path, method: str) -> None:
    d = dictionary()
    getattr(d, method)("file", String("a b.stl"))
    assert d.entryType("file") == "string"
    text, read_back = write_and_read(d, tmp_path / "dict")
    assert written(text, "file", '"a b.stl"')
    assert read_back.get[str]("file") == "a b.stl"


def test_str_with_quotes_is_a_string_token() -> None:
    d = dictionary()
    d.set("file", '"a b.stl"')
    assert d.entryType("file") == "string"


def test_single_word_is_written_without_warning(no_warnings: None) -> None:
    d = dictionary()
    d.set("solver", Word("PCG"))
    d.add("scheme", Word("div(phi,U)"))
    assert d.entryType("solver") == "word"
    assert d.get[str]("scheme") == "div(phi,U)"


def test_unreadable_text_raises_value_error() -> None:
    d = dictionary()
    d.set("sub", solver_dict("PCG"))
    with pytest.raises(ValueError):
        d.set("x", '"unterminated')
    with pytest.raises(ValueError):
        d.set("sub", '"unterminated')
    assert not d.found("x")
    assert d.subDict("sub").get[str]("solver") == "PCG"


# Gap 4: the get_* readers are deprecated in favour of get[T]


@pytest.mark.parametrize(
    ("reader", "key", "expected"),
    [
        ("get_word", "w", Word("PCG")),
        ("get_scalar", "s", 1.5),
        ("get_vector", "v", vector(1, 2, 3)),
        ("get_tensor", "t", tensor(1, 2, 3, 4, 5, 6, 7, 8, 9)),
        ("get_wordList", "wl", ["a", "b"]),
        ("get_scalarField", "sf", [1.0, 2.0]),
        ("get_vectorField", "vf", [[1.0, 2.0, 3.0]]),
        ("get_tensorField", "tf", [[1.0] * 9]),
    ],
)
def test_get_readers_are_deprecated_but_read(reader: str, key: str, expected: Any) -> None:
    d = dictionary()
    d.set("w", Word("PCG"))
    d.set("s", 1.5)
    d.set("v", vector(1, 2, 3))
    d.set("t", tensor(1, 2, 3, 4, 5, 6, 7, 8, 9))
    d.set("wl", wordList(["a", "b"]))
    d.set("sf", scalarField([1.0, 2.0]))
    d.set("vf", vectorField([[1.0, 2.0, 3.0]]))
    d.set("tf", tensorField([[1.0] * 9]))
    with pytest.deprecated_call(match=r"get\["):
        value = getattr(d, reader)(key)
    if reader == "get_wordList":
        assert value.list() == expected
    elif reader.endswith("Field"):
        assert np.all(np.asarray(value) == np.asarray(expected))
    else:
        assert value == expected


# Gap 5: add takes the same values as set


@pytest.mark.parametrize(
    ("value", "kind"),
    [
        (True, "word"),
        (3, "label"),
        ("Gauss linear", "list"),
        (labelList([1, 2]), "list"),
        (solver_dict("PCG"), "dict"),
    ],
)
def test_add_takes_the_values_of_set(value: Any, kind: str) -> None:
    d = dictionary()
    d.add("x", value)
    assert d.entryType("x") == kind


def test_add_reads_back_label_list_and_dict(tmp_path: Path) -> None:
    d = dictionary()
    d.add("cells", labelList([1, 2]))
    d.add("sub", solver_dict("PCG"))
    _, read_back = write_and_read(d, tmp_path / "dict")
    assert read_back.get[str]("cells").replace(" ", "") == "2(12)"
    assert read_back.subDict("sub").get[str]("solver") == "PCG"


def test_add_keeps_existing_entry() -> None:
    d = dictionary()
    d.set("x", 1)
    d.add("x", 2)
    assert d.get[int]("x") == 1


# Gap 6: remove and isPattern on a file with a literal and a regex entry


@pytest.fixture
def mixed_file(tmp_path: Path) -> dictionary:
    """A dictionary read back from a file with k 1; and "(U|k)" 0.7;"""
    d = dictionary()
    d.set("k", 1.0)
    d.set(Pattern("(U|k)"), 0.7)
    text, read_back = write_and_read(d, tmp_path / "dict")
    assert '"(U|k)"' in text
    return read_back


def test_is_pattern_follows_lookup(mixed_file: dictionary) -> None:
    assert not mixed_file.isPattern("k")
    assert mixed_file.isPattern("U")
    assert mixed_file.isPattern(Pattern("(U|k)"))
    with pytest.raises(KeyError):
        mixed_file.isPattern(Pattern("k"))


def test_remove_str_removes_only_the_literal_entry(mixed_file: dictionary) -> None:
    assert mixed_file.remove("k")
    assert mixed_file.keys() == [Pattern("(U|k)")]
    assert mixed_file.get[float]("k") == 0.7
    assert not mixed_file.remove("U")


def test_remove_pattern_removes_only_the_regex_entry(mixed_file: dictionary) -> None:
    assert mixed_file.remove(Pattern("(U|k)"))
    assert mixed_file.keys() == ["k"]
    assert mixed_file.get[float]("k") == 1.0
    assert not mixed_file.found("U")


# A str key is always literal, even where it spells a regex entry


def test_remove_str_never_removes_a_regex_entry(mixed_file: dictionary, no_warnings: None) -> None:
    assert not mixed_file.remove("(U|k)")
    mixed_file.set(Pattern("U.*"), 2.0)
    assert not mixed_file.remove("U.*")
    assert mixed_file.keys() == ["k", Pattern("(U|k)"), Pattern("U.*")]


@pytest.fixture
def regex_word_block() -> dictionary:
    """A dictionary with the regex block "U.*" { solver PCG; }, its key a valid word"""
    d = dictionary()
    d.set(Pattern("U.*"), solver_dict("PCG"))
    return d


@pytest.mark.parametrize("method", ["set", "add", "subDictOrAdd"])
def test_str_spelling_a_regex_entry_raises_and_leaves_it(
    regex_word_block: dictionary, method: str
) -> None:
    """A dictionary holds one entry per spelling: a literal U.* would replace "U.*"."""
    with pytest.raises(ValueError, match=r'Pattern\("U\.\*"\)'):
        if method == "subDictOrAdd":
            regex_word_block.subDictOrAdd("U.*")
        else:
            getattr(regex_word_block, method)("U.*", solver_dict("GAMG"))
    assert regex_word_block.keys() == [Pattern("U.*")]
    assert regex_word_block.subDict("Ux").get[str]("solver") == "PCG"
    assert regex_word_block.subDict(Pattern("U.*")).get[str]("solver") == "PCG"


def test_pattern_still_addresses_the_regex_entry(
    regex_word_block: dictionary, no_warnings: None
) -> None:
    regex_word_block.subDictOrAdd(Pattern("U.*")).set("solver", Word("GAMG"))
    assert regex_word_block.subDict("Ux").get[str]("solver") == "GAMG"
    regex_word_block.set(Pattern("U.*"), 1.0)
    assert regex_word_block.get[float]("Ux") == 1.0
    assert regex_word_block.remove(Pattern("U.*"))
    assert regex_word_block.keys() == []


@pytest.mark.parametrize("method", ["set", "add"])
def test_word_of_several_tokens_is_deprecated(method: str) -> None:
    d = dictionary()
    with pytest.deprecated_call(match="not a single word"):
        getattr(d, method)("div", Word("Gauss linear"))
    assert d.entryType("div") == "list"
    assert d.get[str]("div") == "Gauss linear"


def test_str_key_that_is_no_word_leaves_a_regex_entry(pattern_block: dictionary) -> None:
    with pytest.raises(ValueError, match="Pattern"):
        pattern_block.set("(U|k)", solver_dict("GAMG"))
    with pytest.raises(ValueError, match="Pattern"):
        pattern_block.subDictOrAdd("(U|k)")
    assert pattern_block.keys() == [Pattern("(U|k)")]
    assert pattern_block.subDict("U").get[str]("solver") == "PCG"


# A str key of a writer is one OpenFOAM word; any other text raises ValueError


def write_with(d: dictionary, method: str, key: str) -> None:
    if method == "subDictOrAdd":
        d.subDictOrAdd(key)
    else:
        getattr(d, method)(key, 1.0)


WRITERS = ["set", "add", "subDictOrAdd"]


@pytest.mark.parametrize("method", WRITERS)
@pytest.mark.parametrize(
    "key",
    [
        "U",
        "p_rgh",
        "alpha.water",
        "U.*",
        "div(phi,U)",
        "laplacian(nuEff,U)",
        "interpolate((1|A(U)))",
        "div((nuEff*dev2(T(grad(U)))))",
    ],
)
def test_str_key_of_one_word_is_written(
    tmp_path: Path, method: str, key: str, no_warnings: None
) -> None:
    d = dictionary()
    write_with(d, method, key)
    _, read_back = write_and_read(d, tmp_path / "dict")
    assert read_back.keys() == [key]
    assert not read_back.isPattern(key)


@pytest.mark.parametrize("method", WRITERS)
@pytest.mark.parametrize(
    "key",
    ["(U|k)", ".*", "a b", " U", "", "1", "-x", "a;", "a//b", "a{", '"U"', "$U", "#include"],
)
def test_str_key_that_is_no_word_raises_value_error(method: str, key: str) -> None:
    d = dictionary()
    with pytest.raises(ValueError, match=r"Pattern\("):
        write_with(d, method, key)
    assert d.keys() == []


# Gap 7: keys()


def test_keys_name_literal_and_regex_entries(mixed_file: dictionary) -> None:
    keys = mixed_file.keys()
    assert keys == ["k", Pattern("(U|k)")]
    assert isinstance(keys[0], str)
    assert isinstance(keys[1], Pattern)


def test_keys_copy_a_dictionary(tmp_path: Path, mixed_file: dictionary, no_warnings: None) -> None:
    mixed_file.set("div", "Gauss linear")
    mixed_file.set(Pattern("(V|W)"), solver_dict("PCG"))
    copy = dictionary()
    for key in mixed_file.keys():
        if mixed_file.isDict(key):
            copy.set(key, mixed_file.subDict(key))
        else:
            copy.set(key, mixed_file.get[str](key))
    original_text, _ = write_and_read(mixed_file, tmp_path / "original")
    copy_text, read_back = write_and_read(copy, tmp_path / "copy")
    assert copy_text == original_text
    assert read_back.keys() == mixed_file.keys()


def written_value(path: Path) -> str:
    """The text OpenFOAM writes for 1.23456789012e-05 at the current precision"""
    d = dictionary()
    d.set("nu", 1.23456789012e-05)
    d.write(str(path))
    match = re.search(r"^nu\s+(\S+);", path.read_text(), re.MULTILINE)
    assert match is not None
    return match[1]


def test_write_precision_sets_the_digits_and_restores_them(tmp_path: Path) -> None:
    path = tmp_path / "dict"
    with write_precision(8):
        with write_precision(16):
            assert written_value(path) == "1.23456789012e-05"
        assert written_value(path) == "1.2345679e-05"


def test_write_precision_restores_the_digits_after_an_error(tmp_path: Path) -> None:
    path = tmp_path / "dict"
    with write_precision(8):
        with pytest.raises(RuntimeError, match="inside"):
            with write_precision(16):
                raise RuntimeError("inside")
        assert written_value(path) == "1.2345679e-05"
