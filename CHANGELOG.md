# Changelog and versioning policy

## Versioning

LJON versions are `MAJOR.MINOR`; this repository's releases are `MAJOR.MINOR.PATCH`.

* **Before 1.0** a new minor version (0.2 → 0.3) may change the format in ways that make existing documents invalid or change their meaning. Each such change is listed here, with what a document needs to stay valid. A patch release (0.3.0 → 0.3.1) never changes the format: it fixes the implementations, the tests or the wording of the specification.
* **From 1.0 on** a minor version will only add: every valid 1.x document stays valid with the same meaning in every later 1.y. Anything else needs a new major version.
* The specification is the authority. Where an implementation and the specification disagree, the implementation is wrong; where the specification is unclear or contradicts itself, that is a specification bug and is fixed in a patch release if the fix invalidates no document that the implementations accept, otherwise in the next minor version.
* The conformance fixtures in `tests/fixtures/` carry the version they belong to. An implementation states which version it implements.

1.0 has no date. It needs, at least, use outside this repository and a measurement of how language models handle the format.

## 0.3.0

Format (specification §12 has the same list with section references):

* Complete JSON data model: `any` arrays hold objects and arrays; the root may be an array or a scalar; keys and field names may be quoted.
* Null token `~` in every value position. **Breaking:** an empty cell in a row, which was null in v0.2, is now an error.
* Nullability is explicit: a typed element or field accepts null only with `?`.
* Reserved characters are gone: bare values may contain `: ; [ ] < > #`. **Breaking:** a bare value `~` is now null.
* Counted closers `]N`.
* Types: `any`, `decimal`, ranges, string enums, nested field groups, untyped fields, aliases as field types, standalone type definitions.
* `ISODATE` is validated. **Breaking:** values that are not a date or date-time are now errors.
* A canonical JSON → LJON encoding, so that every JSON value has exactly one LJON text.

Repository:

* C++: event reader (`Parser::parse_events`), streaming writer (`StreamWriter`), formatter (`ljon::format`), canonical writer with `typed` and `counts` options.
* `ljon` command-line tool: `check`, `fmt`, `to-json`, `from-json`, `from-csv`.
* Python and TypeScript implementations (reader and canonical writer).
* Language-neutral conformance fixtures, passed by all three implementations.
* Token benchmark against JSON and TOON.
* TextMate grammar for editors (untested in an editor).

## 0.2.0

* Quoted values with escapes, comments on their own lines, strict whitespace rules, typed arrays with aliases, duplicate keys kept in order, 64-bit integer and float range checks, UTF-8 validation.
* C++ reader made line-driven and non-recursive; writer added; test suite and CI added.

## 0.1

* Initial specification and C++ parser.
