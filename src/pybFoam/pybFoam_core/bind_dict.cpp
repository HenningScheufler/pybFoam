/*---------------------------------------------------------------------------*\
            Copyright (c) 20212, Henning Scheufler
-------------------------------------------------------------------------------
License
    This file is part of the pybFoam source code library, which is an
    unofficial extension to OpenFOAM.
    OpenFOAM is free software: you can redistribute it and/or modify it
    under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.
    OpenFOAM is distributed in the hope that it will be useful, but WITHOUT
    ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
    FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
    for more details.
    You should have received a copy of the GNU General Public License
    along with OpenFOAM.  If not, see <http://www.gnu.org/licenses/>.

\*---------------------------------------------------------------------------*/

#include "bind_dict.hpp"
#include "OFstream.H"
#include "Fstream.H"
#include "IOobject.H"
#include "dictionaryEntry.H"
#include "entry.H"
#include "SolverPerformance.H"
#include "List.H"
#include <nanobind/stl/variant.h>
#include <unordered_map>
#include <functional>
#include <variant>

namespace nb = nanobind;

namespace Foam
{

    dictionary read_dictionary(
        const std::string &file_name)
    {
        autoPtr<IFstream> dictFile(new IFstream(file_name));
        if (!dictFile->good())
        {
            throw std::runtime_error("Could not open dictionary file: " + file_name);
        }
        dictionary dict(dictFile(), true);
        return dict;
    }

    // A regex key, written quoted in a dictionary file: Python's Pattern("(U|k)")
    struct Pattern : keyType
    {
        explicit Pattern(const std::string &regex)
            : keyType(regex, keyType::REGEX)
        {}
    };

    // A key from Python: a str is a plain word, a Pattern addresses the regex entry itself
    using Key = std::variant<std::string, Pattern>;

    bool isRegex(const Key &key)
    {
        return std::holds_alternative<Pattern>(key);
    }

    // The key as toc() spells it: a Pattern without its quotes
    const std::string &keyName(const Key &key)
    {
        return std::visit([](const auto &k) -> const std::string & { return k; }, key);
    }

    // The key as a dictionary file writes it, for error messages
    std::string keyLabel(const Key &key)
    {
        return isRegex(key) ? '"' + keyName(key) + '"' : keyName(key);
    }

    keyType toKeyType(const Key &key)
    {
        return isRegex(key) ? keyType(std::get<Pattern>(key)) : keyType(word(keyName(key)));
    }

    // The entry stored under key as toc() spells it, or nullptr; a Pattern names only a
    // regex entry
    const entry *findStored(const dictionary &dict, const Key &key)
    {
        const entry *e = dict.findEntry(word(keyName(key), false), keyType::LITERAL);
        return (e && (!isRegex(key) || e->keyword().isPattern())) ? e : nullptr;
    }

    // The entry for key, or nullptr: a Pattern is the regex entry itself; a str matches as
    // in dictionary::findEntry (literal, then regex keys)
    const entry *lookup(const dictionary &dict, const Key &key)
    {
        return isRegex(key) ? findStored(dict, key) : dict.findEntry(word(keyName(key)));
    }

    // e, which was looked up under key; a Python KeyError if there is none
    const entry &requireEntry(const entry *e, const Key &key)
    {
        if (!e)
        {
            throw nb::key_error(("Key '" + keyLabel(key) + "' not found in dictionary").c_str());
        }
        return *e;
    }

    // Makes err throw instead of exiting, while in scope
    class ScopedThrowing
    {
        error &err_;
        bool prev_;

    public:
        explicit ScopedThrowing(error &err)
            : err_(err),
              prev_(err.throwExceptions(true))
        {}

        ~ScopedThrowing()
        {
            err_.throwExceptions(prev_);
        }
    };

    // Makes FatalError and FatalIOError throw instead of exiting, while in scope
    class ThrowingErrors
    {
        ScopedThrowing error_{FatalError};
        ScopedThrowing ioError_{FatalIOError};
    };

    // Reads is into value; false where OpenFOAM would have exited
    template <class Type>
    bool tryRead(ITstream &is, Type &value)
    {
        try
        {
            ThrowingErrors guard;
            is >> value;
        }
        catch (const error &)
        {
            // The thrown error carries no message; the entry text says more
            return false;
        }
        return !is.bad() && is.nRemainingTokens() == 0;
    }

    // Reads key from dict as Type, raising a Python KeyError or TypeError where OpenFOAM
    // would exit. Unlike dictionary::get, the excess-token check does not std::exit when
    // no argList was constructed.
    template <class Type>
    Type readEntry(const dictionary &dict, const Key &key, const std::string &typeName)
    {
        const entry &e = requireEntry(lookup(dict, key), key);
        if (!e.isStream())
        {
            throw nb::type_error(
                ("Entry '" + keyLabel(key) + "' is a sub-dictionary, not a " + typeName).c_str());
        }
        ITstream &is = e.stream();
        Type value;
        if (!tryRead(is, value))
        {
            throw nb::type_error(
                ("Entry '" + keyLabel(key) + "' = '" + is.toString() + "' is not a " + typeName)
                    .c_str());
        }
        return value;
    }

    template <class Type>
    Type get(dictionary &dict, const std::string key)
    {
        return readEntry<Type>(dict, key, "value of the requested type");
    }

    template <class Type>
    void set(dictionary &dict, const Key &key, const Type T)
    {
        dict.set<Type>(toKeyType(key), T);
    }

    template <class Type>
    void add(dictionary &dict, const Key &key, const Type T)
    {
        dict.add<Type>(toKeyType(key), T);
    }

    // The kind of a single token: "bool", "label", "scalar", "string", "word", else "list"
    std::string tokenType(const token &tok)
    {
        if (tok.isBool()) return "bool";
        if (tok.isLabel()) return "label";
        if (tok.isScalar()) return "scalar";
        if (tok.isQuotedString()) return "string";
        if (tok.isWord()) return "word";
        return "list";
    }

    // The kind of a stream entry, from its tokens: "label", "scalar", "bool", "word",
    // "string", or "list" for anything that is not a single such token
    std::string entryType(const dictionary &dict, const Key &key)
    {
        const entry &e = requireEntry(lookup(dict, key), key);
        if (e.isDict())
        {
            return "dict";
        }
        const ITstream &is = e.stream();
        return is.size() == 1 ? tokenType(is[0]) : "list";
    }

    // Whether the entry stored under key (spelled as toc() spells it) is a regex key
    bool isPattern(const dictionary &dict, const Key &key)
    {
        return requireEntry(findStored(dict, key), key).keyword().isPattern();
    }

    // Helper function to lookup List<SolverPerformance<Type>> and return as std::vector
    // OpenFOAM stores solver performance as List<SolverPerformance<Type>>
    template <class Type>
    std::vector<SolverPerformance<Type>> lookupSolverPerformanceList(const dictionary &dict, const std::string &fieldName)
    {
        // Check if entry exists first
        const entry *e = dict.findEntry(word(fieldName), keyType::LITERAL);
        if (!e)
        {
            throw std::runtime_error(
                "Entry " + fieldName + " not found in dictionary");
        }

        const std::string notReadable =
            "Entry " + fieldName + " could not be read as List<SolverPerformance<"
          + pTraits<Type>::typeName + ">> type";

        // The dictionary stores List<SolverPerformance<Type>>
        List<SolverPerformance<Type>> sp;
        bool success = false;
        try
        {
            // FatalIOError throws while in scope, to catch type mismatches
            ScopedThrowing guard(FatalIOError);
            success = dict.readIfPresent(word(fieldName), sp);
        }
        catch (const Foam::error &err)
        {
            throw std::runtime_error(notReadable + ": " + std::string(err.what()));
        }

        if (!success || sp.empty())
        {
            throw std::runtime_error(notReadable + " or is empty");
        }

        // Convert to std::vector for Python compatibility
        return std::vector<SolverPerformance<Type>>(sp.begin(), sp.end());
    }

}

class DictionaryGetProxy
{
public:
    using GetterFunc = std::function<nb::object(Foam::dictionary &, const Foam::Key &)>;
    static std::unordered_map<std::string, GetterFunc> &type_registry()
    {
        static std::unordered_map<std::string, GetterFunc> reg;
        return reg;
    }

    // The getter registered for the Python type py_type, for dictionary.<method>
    static const GetterFunc &getter(nb::object py_type, const std::string &method)
    {
        std::string type_name = nb::cast<std::string>(py_type.attr("__name__"));
        auto &reg = type_registry();
        auto it = reg.find(type_name);
        if (it == reg.end())
            throw std::runtime_error("Unsupported type for dictionary." + method + ": " + type_name);
        return it->second;
    }

    Foam::dictionary &dict;
    DictionaryGetProxy(Foam::dictionary &d) : dict(d) {}

    nb::object operator[](nb::object py_type)
    {
        struct TypeCaller
        {
            Foam::dictionary &dict;
            GetterFunc func;
            TypeCaller(Foam::dictionary &d, GetterFunc f) : dict(d), func(f) {}

            nb::object operator()(const Foam::Key &key) const
            {
                Foam::requireEntry(Foam::lookup(dict, key), key);
                return func(dict, key);
            }
        };

        return nb::cpp_function(TypeCaller(dict, getter(py_type, "get")));
    }

    template <typename T>
    static void register_type(const std::string &py_name)
    {
        type_registry()[py_name] = [py_name](Foam::dictionary &d, const Foam::Key &key)
        {
            return nb::cast(Foam::readEntry<T>(d, key, py_name));
        };
    }
};

class DictionaryGetOrDefaultProxy
{
public:
    using GetterFunc = DictionaryGetProxy::GetterFunc;

    Foam::dictionary &dict;
    DictionaryGetOrDefaultProxy(Foam::dictionary &d) : dict(d) {}

    nb::object operator[](nb::object py_type)
    {
        struct TypeCaller
        {
            Foam::dictionary &dict;
            GetterFunc func;
            TypeCaller(Foam::dictionary &d, GetterFunc f) : dict(d), func(f) {}

            nb::object operator()(const Foam::Key &key, nb::object default_value) const
            {
                if (!Foam::lookup(dict, key))
                {
                    return default_value;
                }
                return func(dict, key);
            }
        };
        return nb::cpp_function(
            TypeCaller(dict, DictionaryGetProxy::getter(py_type, "getOrDefault")),
            nb::arg("key"), nb::arg("default_value").none());
    }
};

namespace
{

using DictClass = nb::class_<Foam::dictionary>;

// Constructors
void bind_dict_construction(DictClass &cls)
{
    cls
        .def(nb::init<const std::string &>())
        .def_static("read", [](const std::string &filename) -> Foam::dictionary *
                    {
            // Allocate on heap and return pointer
            return new Foam::dictionary(Foam::read_dictionary(filename)); }, nb::rv_policy::take_ownership)
        .def(nb::init<>())
        .def(nb::init<const Foam::dictionary &>());
}

// Keys, entry kinds and sub-dictionaries
void bind_dict_introspection(DictClass &cls)
{
    cls
        .def("toc", &Foam::dictionary::toc)
        .def("clear", &Foam::dictionary::clear)
        .def("found", [](const Foam::dictionary &self, const Foam::Key &key)
             { return Foam::lookup(self, key) != nullptr; })
        .def("isDict", [](const Foam::dictionary &self, const Foam::Key &key)
             {
                 const Foam::entry *e = Foam::lookup(self, key);
                 return e && e->isDict();
             })
        .def("subDict", [](Foam::dictionary &self, const Foam::Key &key)
             {
                 // subDict() aborts on a stream entry, which no error mode can catch
                 const Foam::entry &e = Foam::requireEntry(Foam::lookup(self, key), key);
                 if (!e.isDict())
                     throw nb::type_error(
                         ("Entry '" + Foam::keyLabel(key) + "' is not a sub-dictionary").c_str());
                 return const_cast<Foam::dictionary *>(&e.dict());
             },
             nb::rv_policy::reference_internal)
        .def("entryType", &Foam::entryType, nb::arg("key"),
             "The kind of an entry: 'dict', 'label', 'scalar', 'bool', 'word', 'string' or 'list'")
        .def("isPattern", &Foam::isPattern, nb::arg("key"),
             "Whether the entry stored under key, spelled as toc() spells it, is a regex key")
        .def("subDictOrAdd", [](Foam::dictionary &self, const Foam::Key &key) -> Foam::dictionary &
             {
                 // As dictionary::subDictOrAdd, but a TypeError instead of exiting on a stream entry
                 const Foam::entry *e = Foam::lookup(self, key);
                 if (!e)
                     e = self.set(Foam::toKeyType(key), Foam::dictionary());
                 if (!e->isDict())
                     throw nb::type_error(
                         ("Entry '" + Foam::keyLabel(key) + "' is not a sub-dictionary").c_str());
                 return const_cast<Foam::dictionary &>(e->dict());
             },
             nb::rv_policy::reference_internal)
        .def("remove", [](Foam::dictionary &self, const Foam::Key &key)
             {
                 const Foam::entry *e = Foam::findStored(self, key);
                 return e && self.remove(e->keyword());
             });
}

// Writes dict to os between the OpenFOAM banner and dividers
void writeWithBanner(const Foam::dictionary &dict, Foam::Ostream &os)
{
    Foam::IOobject::writeBanner(os);
    Foam::IOobject::writeDivider(os);
    dict.write(os, false);
    Foam::IOobject::writeEndDivider(os);
}

void bind_dict_output(DictClass &cls)
{
    cls
        .def("write", [](const Foam::dictionary &self, const std::string file_name)
             {
            Foam::fileName dictFileName(file_name);
            Foam::OFstream os(dictFileName);
            writeWithBanner(self, os); })
        .def("print", [](const Foam::dictionary &self)
             { writeWithBanner(self, Foam::Info); });
}

void bind_dict_typed_reads(DictClass &cls)
{
    cls
        .def("get_word", &Foam::get<Foam::word>)
        .def("get_scalar", &Foam::get<Foam::scalar>)
        .def("get_vector", &Foam::get<Foam::vector>)
        .def("get_tensor", &Foam::get<Foam::tensor>)
        .def("get_wordList", &Foam::get<Foam::List<Foam::word>>)
        .def("get_scalarField", &Foam::get<Foam::Field<Foam::scalar>>)
        .def("get_vectorField", &Foam::get<Foam::Field<Foam::vector>>)
        .def("get_tensorField", &Foam::get<Foam::Field<Foam::tensor>>);
}

// nanobind tries the set overloads in this order
void bind_dict_set(DictClass &cls)
{
    cls
        .def("set", &Foam::set<Foam::word>)
        .def("set", &Foam::set<bool>)          // bool MUST come before scalar (bool is subtype of float in Python)
        .def("set", &Foam::set<Foam::scalar>)
        .def("set", &Foam::set<Foam::vector>)
        .def("set", &Foam::set<Foam::tensor>)
        .def("set", &Foam::set<Foam::List<Foam::word>>)
        .def("set", &Foam::set<Foam::Field<Foam::scalar>>)
        .def("set", &Foam::set<Foam::Field<Foam::vector>>)
        .def("set", &Foam::set<Foam::Field<Foam::tensor>>)
        .def("set", &Foam::set<Foam::List<Foam::label>>)
        .def("set", [](Foam::dictionary &self, const Foam::Key &key, const Foam::dictionary& subDict)
             { self.set(Foam::toKeyType(key), subDict); });
}

// nanobind tries the add overloads in this order
void bind_dict_add(DictClass &cls)
{
    cls
        .def("add", [](Foam::dictionary &self, const Foam::entry &e, bool merge)
             { self.add(e, merge); })
        .def("add", [](Foam::dictionary &self, const Foam::Key &key, const Foam::word& value)
             { Foam::add<Foam::word>(self, key, value); }, nb::arg("key"), nb::arg("value"))
        .def("add", &Foam::add<Foam::scalar>)
        .def("add", &Foam::add<Foam::vector>)
        .def("add", &Foam::add<Foam::tensor>)
        .def("add", &Foam::add<Foam::List<Foam::word>>)
        .def("add", &Foam::add<Foam::Field<Foam::scalar>>)
        .def("add", &Foam::add<Foam::Field<Foam::vector>>)
        .def("add", &Foam::add<Foam::Field<Foam::tensor>>);
}

void bind_dict_solver_performance(DictClass &cls)
{
    cls
        .def("lookupSolverPerformanceScalarList", &Foam::lookupSolverPerformanceList<Foam::scalar>)
        .def("lookupSolverPerformanceVectorList", &Foam::lookupSolverPerformanceList<Foam::vector>)
        .def("lookupSolverPerformanceTensorList", &Foam::lookupSolverPerformanceList<Foam::tensor>);
}

// dict.get[T](key) and dict.getOrDefault[T](key, default)
void bind_dict_get_proxies(nb::module_ &m, DictClass &cls)
{
    cls
        .def_prop_ro("get", [](Foam::dictionary &self)
                               { return DictionaryGetProxy(self); }, nb::rv_policy::reference_internal)
        .def_prop_ro("getOrDefault", [](Foam::dictionary &self)
                               { return DictionaryGetOrDefaultProxy(self); }, nb::rv_policy::reference_internal);

    nb::class_<DictionaryGetProxy>(m, "DictionaryGetProxy")
        .def("__getitem__", &DictionaryGetProxy::operator[]);

    nb::class_<DictionaryGetOrDefaultProxy>(m, "DictionaryGetOrDefaultProxy")
        .def("__getitem__", &DictionaryGetOrDefaultProxy::operator[]);
}

// The Python types T that dict.get[T] and dict.getOrDefault[T] accept
void register_dict_get_types()
{
    DictionaryGetProxy::type_registry()["str"] = [](Foam::dictionary &d, const Foam::Key &key)
    {
        auto *entry = Foam::lookup(d, key);
        if (entry->isDict())
        {
            throw nb::type_error(
                ("Entry '" + Foam::keyLabel(key) + "' is a sub-dictionary, not a str").c_str());
        }
        return nb::cast(entry->stream().toString());
    };
    DictionaryGetProxy::register_type<Foam::scalar>("float");
    DictionaryGetProxy::register_type<Foam::label>("int");
    DictionaryGetProxy::register_type<bool>("bool");
    DictionaryGetProxy::register_type<Foam::word>("Word");
    DictionaryGetProxy::register_type<Foam::vector>("vector");
    DictionaryGetProxy::register_type<Foam::tensor>("tensor");
    DictionaryGetProxy::register_type<Foam::List<Foam::word>>("wordList");
    DictionaryGetProxy::register_type<Foam::Field<Foam::scalar>>("scalarField");
    DictionaryGetProxy::register_type<Foam::Field<Foam::vector>>("vectorField");
    DictionaryGetProxy::register_type<Foam::Field<Foam::tensor>>("tensorField");
}

} // namespace

void bindDict(nanobind::module_ &m)
{
    nb::class_<Foam::keyType>(m, "keyType")
        .def(nb::init<const Foam::word &>())
        .def("__init__", [](Foam::keyType *self, const std::string &str)
             { new (self) Foam::keyType(Foam::word(str)); });

    nb::class_<Foam::Pattern, Foam::keyType>(m, "Pattern",
        "A regex key, written quoted in a dictionary file: d.set(Pattern(\"(U|k)\"), 0.7)")
        .def(nb::init<const std::string &>(), nb::arg("regex"))
        .def("__str__", [](const Foam::Pattern &self) { return std::string(self); })
        .def("__repr__", [](const Foam::Pattern &self)
             { return nb::str("Pattern({!r})").format(std::string(self)); })
        .def("__eq__", [](const Foam::Pattern &self, const Foam::Key &other)
             { return std::string(self) == Foam::keyName(other); }, nb::is_operator())
        .def("__hash__", [](const Foam::Pattern &self)
             { return nb::hash(nb::str(self.c_str())); });

    nb::class_<Foam::entry>(m, "entry");

    // The groups keep the original registration order: nanobind tries the
    // overloads of a method in the order they were registered
    DictClass cls(m, "dictionary");
    bind_dict_construction(cls);
    bind_dict_introspection(cls);
    bind_dict_output(cls);
    bind_dict_typed_reads(cls);
    bind_dict_set(cls);
    bind_dict_add(cls);
    bind_dict_solver_performance(cls);
    bind_dict_get_proxies(m, cls);

    // Register types for get directly
    register_dict_get_types();
}
