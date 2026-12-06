# Token benchmark

How many tokens the same data takes as JSON, TOON and LJON.

**What this is:** a size comparison under two tokenizers (tiktoken's
`o200k_base` and `cl100k_base`). **What it is not:** a measurement of how
accurately a language model reads or writes any of these formats. That has not
been measured for LJON.

## Method

* [`token_benchmark.py`](token_benchmark.py) generates six data sets from a fixed seed.
* JSON: Python's `json` module, pretty (indent 2) and compact.
* LJON: [`python/ljon.py`](../python/ljon.py), the canonical encoding of
  specification section 10 without indentation, typed and untyped. Each text is
  read back and compared with the input.
* TOON: `toon::encode` of [toonplusplus](https://github.com/PatrickvL/toonplusplus)
  (TOON 4.4, default options), through [`json_to_toon.cpp`](json_to_toon.cpp),
  which also decodes its output and compares it with the input.

```bash
c++ -std=c++17 -I ../toonplusplus -I ../toonplusplus/tests -o json_to_toon bench/json_to_toon.cpp
python3 bench/token_benchmark.py --toon-encoder ./json_to_toon --markdown
```

## Results (2026-12-06, LJON v0.3, tiktoken 0.7.0)

**o200k_base**

| Data set | JSON pretty | JSON compact | TOON | LJON | LJON untyped |
|---|---:|---:|---:|---:|---:|
| employees: 100 uniform flat rows | 5806 | 3412 | 1980 | 1789 | 1779 |
| addresses: 60 uniform rows with nested objects | 4793 | 2802 | 1681 | 1571 | 1561 |
| orders: 50 rows with a nested object and nested rows | 6003 | 3373 | 3550 | 3292 | 3092 |
| events: 60 records of differing shape | 3372 | 2158 | 2590 | 2256 | 2256 |
| config: nested configuration, no tables | 1127 | 654 | 774 | 675 | 675 |
| series: 200 numbers and 200 short strings | 2381 | 1571 | 1550 | 1575 | 1575 |
| **total** | **23482** | **13970** | **12125** | **11158** | **10938** |
| relative to JSON compact | 168% | 100% | 87% | 80% | 78% |

**cl100k_base**

| Data set | JSON pretty | JSON compact | TOON | LJON | LJON untyped |
|---|---:|---:|---:|---:|---:|
| employees: 100 uniform flat rows | 5860 | 3465 | 2017 | 1826 | 1816 |
| addresses: 60 uniform rows with nested objects | 4825 | 2779 | 1702 | 1594 | 1583 |
| orders: 50 rows with a nested object and nested rows | 6031 | 3300 | 3568 | 3313 | 3113 |
| events: 60 records of differing shape | 3367 | 2138 | 2585 | 2245 | 2245 |
| config: nested configuration, no tables | 1120 | 627 | 773 | 668 | 668 |
| series: 200 numbers and 200 short strings | 2381 | 1570 | 1531 | 1575 | 1575 |
| **total** | **23584** | **13879** | **12176** | **11221** | **11000** |
| relative to JSON compact | 170% | 100% | 88% | 81% | 79% |

## Reading the results

* On uniform rows (`employees`, `addresses`) LJON and TOON are both far below
  JSON; LJON is about 6-10% below TOON here.
* `orders` has rows that hold a nested array, so neither format can use a table
  for the outer array; both write the inner `items` as rows.
* On data without tables (`events`, `config`) **compact JSON is smaller than
  both** LJON and TOON; LJON is smaller than TOON.
* On long scalar arrays (`series`) **TOON is smaller than LJON**: TOON writes
  them on one line, LJON one element per line.
* The data sets are synthetic and few. Other data will give other numbers.
