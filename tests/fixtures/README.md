# LJON conformance fixtures

Language-neutral test cases for LJON v0.3 implementations. The specification
(`ljon_v0.3_specification.md`) defines conformance; these fixtures exercise it.

## `decode.json`

Each test has an `input` (an LJON document) and either

* `expected`: the JSON value the document reads as, under the JSON mapping of
  specification section 10; or
* `error: true`: the document must be rejected. `line`, when present, is the
  1-based line a reader that reports lines must report.

## `encode.json`

Each test has an `input` (a JSON value), the `expected` canonical LJON text of
specification section 10, and optional `options`: `untyped` (the untyped
variant) and `counts` (closers written as `]N`).

Reading the expected text gives back the input, except where a test is marked
`lossy: true`: there an int sits in a float column and reads back as a float,
or rows differ in key order and read back in the declared order.

## Notes for implementers

* Compare numbers by value. An implementation that tells ints from floats
  should also compare the kind: a JSON number written with a fraction or an
  exponent is a float, any other an int. The encode cases avoid integer-valued
  floats outside float arrays, so that hosts with a single number type pass.
* Compare objects with their key order.
* Ill-formed UTF-8 cannot be written in JSON; test it in each implementation.
* Key your runner on file and index, not on `name`.
