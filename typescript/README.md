# LJON for TypeScript

A dependency-free TypeScript implementation of LJON v0.3 (`../ljon_v0.3_specification.md`): a reader and the canonical JSON to LJON writer of specification section 10, in one module, `ljon.ts`.

## API

```ts
import { parse, stringify, LjonError } from './ljon.ts';

parse(text: string): LjonValue
stringify(value: unknown, options?: { typed?: boolean; counts?: boolean; indent?: number }): string
```

- `parse` reads an LJON document into plain JS data: objects (key order kept), arrays, strings, numbers, booleans, `null`. It performs all validation the specification requires and throws `LjonError` (with a 1-based `line`) on malformed input. Duplicate keys keep the last value at the first position. `decimal` and `ISODATE` values are strings. Ints are `number` within the safe-integer range and `bigint` beyond it (up to 64 bits; wider is an error). Nesting deeper than 128 open blocks is an error.
- `stringify` writes the canonical encoding. `typed: false` gives the untyped variant, `counts: true` writes closers as `]N`, `indent` is spaces per open block (default 2). It accepts `null`, booleans, numbers, `bigint` (64-bit), strings, arrays and plain objects, and throws `LjonError` for NaN, Infinity, `bigint` outside 64 bits, `undefined`, functions, symbols, non-plain objects and unpaired surrogates.
- `LjonError extends Error` with `line: number | undefined`.

## Tests

```
node test_fixtures.ts        # or: npm test
```

Needs Node 22.18 or newer, which runs `.ts` files by stripping types without a flag (the sources use only erasable TypeScript syntax). Run from any directory; the fixtures are found relative to the script. The script runs `../tests/fixtures/decode.json` and `encode.json` plus extra checks (NaN and bigint handling, `__proto__` keys, nesting depth, 64-bit bounds, and a seeded randomised round trip) and exits non-zero on any failure.

Tested with Node 22.19.0 type stripping only. The code has NOT been compiled with `tsc`, so type errors that stripping ignores have not been looked for.

## Limits

- Tree API only: no event reader, streaming writer or formatter as in the C++ reference (`ljon_parser.h`). The whole document is held in memory.
- JS has one number type. An integer-valued number in int64 range is written as an int, so `1.0` and `1` are the same value; any other number is a float. An integer-valued number of 2^63 or more is a float and is written with `.0` where the type is inferred. `parse` returns a `bigint` for ints beyond the safe range, so a round trip of `2**60` gives `2n**60n`; compare numbers by value.
- Plain objects order integer-like keys (`"1"`, `"2"`) ascending before all other keys, so documents with such keys do not keep their document order after `parse`, and `stringify` writes them in JS order. Other keys keep their order. `__proto__` is handled as an ordinary key.
- `parse` takes a JS string, so the UTF-8 checks reduce to rejecting unpaired surrogates and a leading U+FEFF; ill-formed UTF-8 bytes must be rejected by whoever decodes them.
- Cyclic data is only detected in some shapes (nesting beyond 1024 levels), not guaranteed.
