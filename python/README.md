# LJON for Python

A dependency-free (standard library only) reader and writer for LJON v0.3, in one
module, `ljon.py`. Written for Python 3.8+ syntax; tested only on Python 3.12.

## API

```python
import ljon

ljon.loads(text)                  # LJON text -> dict / list / str / int / float / bool / None
ljon.load(fp)                     # same, from a file object (text, or bytes holding UTF-8)
ljon.dumps(value, typed=True, counts=False, indent=2)   # canonical LJON (spec section 10)
ljon.dump(value, fp, typed=True, counts=False, indent=2)
ljon.LjonError                    # ValueError subclass; .line is the 1-based line, or None
```

* Reading validates everything the specification requires. Duplicate keys keep the
  last value at the first position; `decimal` and `ISODATE` values stay `str`.
  Nesting is limited to 128 open blocks.
* `LjonError.line` is the line of the error; for a block still open at the end
  of the input, the line that opened the innermost such block.
* Writing produces the canonical encoding byte for byte. `typed=False` is the
  untyped variant, `counts=True` writes closers as `]N`. NaN, infinities, ints
  outside 64 bits and lone surrogates raise `LjonError`; unsupported types and
  non-`str` keys raise `TypeError`.
* A float array or column written by `dumps` reads back with every number as a
  float (ints mixed with floats in one array/column are not preserved), and rows
  with differing key order read back in the first row's order.

## Tests

```
python3 python/test_fixtures.py
```

Runs `tests/fixtures/decode.json` and `encode.json` (numbers compared by value and
kind, dict key order compared), plus extra checks (wrong input types, NaN/Infinity,
64-bit bounds, nesting depth, binary files) and a seeded randomised round trip
(typed/untyped, with/without counts). Exit status is non-zero on any failure.

## Limits

Tree API only: there is no event reader, streaming writer or formatter, unlike the
C++ reference (`ljon_parser.h`). Not tested: Python versions other than 3.12, very
large documents (the whole text is held in memory and split into lines), and
performance.
