# LJON v0.3 — Line-based JSON-like Object Notation

## 1. Purpose and Philosophy

LJON is a **deterministic, line-oriented data format** for structured data. It is

* human-readable and minimal,
* fully explicit: every document has exactly one reading, and every malformed document is an error,
* streamable: readable and writable one line at a time, in a single pass,
* typed: arrays declare the type of their elements, with optional constraints,
* complete: every JSON value has an LJON form (§10).

**Design philosophy**

* **One statement per line.** A line is a comment, an entry, an opener, an element or a closer.
* **Explicit closers define structure.** `;` closes an object, `]` closes an array.
* **Indentation carries no meaning.** Leading whitespace is cosmetic and never part of data.
* **No optional whitespace inside a statement.** A space after `:` or around `,` is an error.
* **Errors, not guesses.** A reader never repairs, truncates or reinterprets input.

The keywords MUST, MUST NOT and MAY are used as in RFC 2119.

---

## 2. Document Structure

### 2.1 Encoding

* A document is **UTF-8** text. Ill-formed UTF-8 is an error anywhere in the document, including comments.
* A byte order mark is not allowed.

### 2.2 Lines

* Lines end with LF. A CR immediately before the LF is part of the line ending and is ignored. A CR anywhere else is an ordinary control character.
* The last line MAY omit its line ending.
* **Leading whitespace** (spaces and tabs) of every line is removed before the line is interpreted.
* A line that is then empty is a **blank line** and is ignored everywhere.
* A line that then starts with `#` is a **comment** and is ignored everywhere. There are no end-of-line comments.
* Any other line MUST NOT end with a space or tab.

The remaining lines are the **content lines**.

### 2.3 Root

The first content line that is not a type definition (§6.4) decides the root:

1. If it starts with a key (§3.1) followed by `:` or `<`, the document is the body of an unnamed **root object**: a sequence of statements (§3). The root object has no closer.
2. If it starts with `<`, it MUST be a keyless array opener (§4.1) and the document is a **root array**. Nothing but comments and blank lines may follow its closer.
3. Otherwise it is a **root scalar**: one value, typed as in §5.3. It MUST be the only content line apart from type definitions. A bare root scalar MUST NOT contain `:` or `<`, or start with `;` or `]`; such a string is quoted.

A document without such a line is an empty root object.

---

## 3. Objects

An object is an ordered sequence of statements:

| Statement | Form | Meaning |
| --- | --- | --- |
| Entry | `key:value` | a scalar value (§5) |
| Object block | `key:` … `;` | a nested object |
| Array block | `key<Type>:[` … `]` | a typed array (§4) |
| Type definition | `<Alias:Type>` | names a type (§6.4); adds nothing to the object |

```
title:My Application
database:
  host:localhost
  port:5432
;
```

* An object block opens with `key:` and nothing after the colon. It is closed by a line holding only `;`. An empty object is an opener directly followed by its closer.
* Objects have no type declaration; `key<Type>:` followed by anything other than `[` is an error.
* A `;` or `]` with nothing open to close is an error. A block still open at the end of the document is an error.

### 3.1 Keys

A key is

* an **identifier**, `[A-Za-z_][A-Za-z0-9_]*`, or
* a **quoted key**: a quoted value (§5.2). Any string, including the empty string, can be a key this way.

The key is followed immediately by `:` or `<`.

### 3.2 Duplicate Keys

Duplicate keys are **allowed** and discouraged. The document's data holds every entry, in document order, and an API that looks up a single value by key returns the **last** entry. An API whose objects hold each key once (such as a JSON object, §10) keeps the last value, at the position of the first entry with that key.

---

## 4. Arrays

### 4.1 Declaration

```
key<Type>:[
```

* A type (§6) is **required**; `key:[` is an error.
* Inside an `any` array (§4.4) and at the root (§2.3) the opener is keyless: `<Type>:[`.
* The opener is followed by one element per line and closed by a **closer** line.

### 4.2 Closers

The closer is `]`, or `]N` where N is the number of elements written as a decimal integer without leading zeros. With `]N`, a reader MUST verify the count and reject a mismatch. A writer that streams elements can therefore still state the count, which it knows only at the end; a reader that sees `]N` knows the array was not truncated.

N counts the array's own elements: lines of a scalar array, rows of a compound array, and elements of an `any` array (a nested block counts as one).

### 4.3 Scalar Arrays and Compound Arrays

If `Type` is a scalar type other than `any`, each element line is one value of that type (§5.4).

```
values<int>:[
1
2
]
```

If `Type` is a compound type (§6.2), each element line is a **row**: one cell per leaf field, in field order, separated by `,`. Each row is read as an object whose keys are the field names; a nested field group (§6.2) becomes a nested object.

```
books<{id<int>,title<string>,author<string?>}>:[
101,Dune,Frank Herbert
102,"Smith, John",~
]
```

* A row MUST have exactly as many cells as the type has leaf fields.
* A cell is never empty: an empty string is `""` and null is `~`.
* A cell containing `,` MUST be quoted. No whitespace is allowed around `,`.

### 4.4 `any` Arrays

An array of type `any` holds values of any kind. Each element is one of:

| Element | Form |
| --- | --- |
| Scalar | a value line, typed by its text (§5.3) |
| Object | a line holding only `:`, then statements, then `;` |
| Array | a keyless opener `<Type>:[`, then its elements, then its closer |

```
events<any>:[
startup
:
  type:deploy
  tags<string>:[
  web
  ]
;
<int>:[
1
2
]
]
```

Nested arrays and objects are possible only inside `any` arrays; scalar and compound arrays hold scalars only.

### 4.5 Element Lines

Inside any array a content line is, in this order: a closer if it is `]` or `]` followed only by digits; in an `any` array an object opener if it is `:`, and an array opener if it starts with `<`; otherwise an element. A string that would be taken for one of these, or for a comment, MUST be quoted.

---

## 5. Scalar Values

A scalar is written **bare** or **quoted**, or is the null token.

### 5.1 Bare Values

A bare value is one or more characters and

* MUST NOT start or end with a space or tab,
* MUST NOT start with `"`,
* MUST NOT contain a control character (U+0000–U+001F, U+007F),
* MUST NOT contain `,` when it is a cell of a row.

Every other character is ordinary: `url:https://example.com/a?b=c#d` and `time:10:30:00` need no quotes. A backslash in a bare value is an ordinary character. An entry value MUST NOT be exactly `[`.

### 5.2 Quoted Values

A quoted value starts with `"` and ends with the matching `"`, which MUST be the last character of the value. Inside:

| Written | Means |
| --- | --- |
| `""` | `"` |
| `\\` | `\` |
| `\n` | line feed |
| `\r` | carriage return |
| `\t` | tab |
| `\uXXXX` | the code point U+XXXX (exactly four hexadecimal digits, no surrogates) |

Any other use of `\` is an error, as is a raw control character. A quoted value never continues on the next line.

### 5.3 Inferred Typing

The value of an entry, a root scalar, and an element or cell of type `any` is typed by its text:

1. A **quoted** value is a string.
2. The bare value `~` is **null**.
3. `true` and `false` are bools.
4. Text matching `int` (§5.5) is an int.
5. Text matching `float` (§5.5) is a float.
6. Anything else is a string.

So `version:1` is an int, `version:"1"` and `zip:01234` are strings, and `ip:192.168.1.10` is a string.

### 5.4 Declared Typing

In an array with a declared scalar type, or a cell of a typed field, **the declared type decides**:

| Declared | Accepts | Result |
| --- | --- | --- |
| `string` | any bare or quoted value | string — `123` and `true` stay text |
| `int` | bare text matching `int` | int |
| `float` | bare text matching `int` or `float` | float |
| `decimal` | bare text matching `decimal` | string, kept exactly as written |
| `bool` | bare `true` or `false` | bool |
| `ISODATE` | a bare or quoted date or date-time (§5.6) | string |
| `any` | anything, typed as in §5.3 | |

The bare value `~` is null if the type is nullable (§6.1) or `any`; otherwise it is an error. The string `~` is written `"~"`. Anything else, including a quoted value where a number or bool is declared, is an error. Constraints (§6.1) are checked after typing.

### 5.5 Numbers

```
int     = [ "-" ] ( "0" | nonzero { digit } )
float   = int ( frac [ exp ] | exp )
decimal = int [ frac ]
frac    = "." digit { digit }
exp     = ( "e" | "E" ) [ "+" | "-" ] digit { digit }
```

* An `int` MUST fit a signed 64-bit integer; otherwise it is an error (it is not converted to a float).
* A `float` is an IEEE 754 binary64 value. A magnitude too large for binary64 is an error. There is no syntax for infinity or NaN.
* A `decimal` has no size limit and is not converted to a binary number.

### 5.6 Dates

An `ISODATE` value is a calendar date or a date-time, as in RFC 3339 with the seconds optional:

```
date      = YYYY "-" MM "-" DD
date-time = date "T" hh ":" mm [ ":" ss [ "." digit { digit } ] ] [ "Z" | ( "+" | "-" ) hh ":" mm ]
```

The date MUST exist in the proleptic Gregorian calendar; hours are 00–23, minutes 00–59, seconds 00–60. The value is carried as text, unchanged.

---

## 6. Types

### 6.1 Scalar Types

```
any  int  float  decimal  string  bool  ISODATE
```

Type names are case-sensitive. A scalar type other than `any` may carry a constraint and a nullable mark:

| Form | Meaning |
| --- | --- |
| `int(0..65535)`, `float(0..)`, `decimal(..100)` | inclusive range; either bound may be omitted, not both |
| `string(red\|green\|blue)` | the value MUST be one of the listed members |
| `int?`, `string(a\|b)?` | the value may also be null (`~`) |

Range bounds are written as values of the type. Enum members are one or more of `A-Z a-z 0-9 _ . -`. `any` always admits null and takes neither a constraint nor `?`.

### 6.2 Compound Types

```
{field,field<Type>,...}
```

* One or more fields, comma-separated, no whitespace. Field order is significant.
* A field name is a key (§3.1) and MUST be unique within the type.
* A field without a type is `any`.
* A field's type is a scalar type, an alias, or a compound type. A compound field is a **nested field group**: its leaf fields take the next cells of the row, and the row object gets a nested object under that name.

```
orders<{id<int>,customer<{name<string>,country<string>}>,total<float>}>:[
1,Ada,DK,99
]
```

### 6.3 Aliases

| Form | Meaning |
| --- | --- |
| `key<Alias:Type>:[` | defines `Alias` as `Type` and uses it |
| `key<Alias>:[` | uses a defined alias |

* An alias name is an identifier and MUST NOT be a scalar type name.
* `Type` in a definition is a scalar or compound type; it cannot be another alias. Fields may refer to aliases.
* An alias is valid from the line that defines it to the end of the document, at any nesting depth. Using an undefined alias is an error.
* Redefinition is **allowed but strongly discouraged**; it applies from the redefining line on.

### 6.4 Type Definitions

A line `<Alias:Type>` inside an object (including the root, before any other content) defines an alias without using it. A document can thus state its types up front:

```
<Port:int(1..65535)>
<Server:{host<string>,port<Port>,role<string(primary|backup)>}>
servers<Server>:[
db1,5432,primary
]
```

---

## 7. Null and Empty String

* Null is the bare value `~`. An empty string is `""`.
* In an object, a key that is left out and a key whose value is `~` are different documents; an API MAY report both as null on lookup.

---

## 8. Errors

A conforming reader MUST reject every document that violates this specification and SHOULD report the line number: the line where the violation is found, or, for a block still open at the end of the document, the line that opened the innermost unclosed block. It MUST NOT return partial data for a rejected document. A reader MAY limit nesting depth and MUST report exceeding its limit as an error.

---

## 9. Grammar

The grammar applies to the content lines (§2.2). `NL` is the line ending.

```ebnf
document     = { typedef } ( { statement } | element ) ;

statement    = entry | object_block | array_block | typedef ;
entry        = key ":" value NL ;
object_block = key ":" NL { statement } ";" NL ;
array_block  = key array NL ;
typedef      = "<" alias ":" ( scalar_type | compound ) ">" NL ;

array        = "<" type ">" ":" "[" NL { element_line } closer ;
closer       = "]" [ count ] ;
count        = "0" | nonzero { digit } ;
element_line = value NL                         (* scalar array, or scalar in an any array *)
             | cell { "," cell } NL             (* compound array *)
             | ":" NL { statement } ";" NL      (* object in an any array *)
             | array NL ;                       (* array in an any array *)
element      = value NL | array NL ;            (* root value *)

type         = alias ":" ( scalar_type | compound ) | scalar_type | compound | alias ;
scalar_type  = "any" | base [ "(" constraint ")" ] [ "?" ] ;
base         = "int" | "float" | "decimal" | "string" | "bool" | "ISODATE" ;
constraint   = [ number ] ".." [ number ] | member { "|" member } ;
member       = member_char { member_char } ;
member_char  = letter | digit | "_" | "." | "-" ;
compound     = "{" field { "," field } "}" ;
field        = key [ "<" ( scalar_type | compound | alias ) ">" ] ;

key          = identifier | quoted ;
alias        = identifier ;
identifier   = ( letter | "_" ) { letter | digit | "_" } ;

value        = quoted | bare ;                  (* the bare value ~ is null *)
cell         = value ;                          (* a bare cell holds no "," *)
quoted       = '"' { '""' | "\\" | "\n" | "\r" | "\t" | "\u" hex hex hex hex | char } '"' ;
bare         = ? one or more characters per §5.1 ? ;
```

---

## 10. JSON Mapping

LJON represents every JSON value. A writer converting JSON-model data without type information MUST produce the **canonical encoding** below, so that all implementations emit the same text.

**Scalars.** null → `~`; booleans → `true` / `false`; integers → `int` text. Other numbers → the shortest digits that read back to the same value, written as in ECMAScript `Number::toString`: plain decimal notation when 1e-6 ≤ |x| < 1e21, otherwise `d.ddde+X` / `d.ddde-X` with a lower-case `e`, an explicit sign and no leading zeros in the exponent. A float with an integer value in plain notation gets `.0` where the type is inferred (§5.3), so that it reads back as a float. Negative zero is written as zero.

**Strings.** A string is written bare unless one of these holds, in which case it is quoted:

| Position | Quoted when the string |
| --- | --- |
| Everywhere | is empty; starts or ends with a space or tab; starts with `"`; contains a control character |
| Inferred typing (§5.3) | would read as null, a bool, an int or a float |
| Declared typing (§5.4) | is `~` |
| Entry value | is `[` |
| Array element | starts with `#` or `]`; in an `any` array also is `:` or starts with `<` |
| Row cell | contains `,`; starts with `#` or `]` |
| Root scalar | contains `:` or `<`; starts with `#`, `;`, `]` or U+FEFF (which would read as a byte order mark) |

Inside quotes, `"` is written `""`, backslash `\\`, LF `\n`, CR `\r`, tab `\t`, and any other control character `\u00XX` with lower-case hex digits.

**Objects.** Entries in order; a key is written bare if it is an identifier, else quoted. A nested object is an object block. The root object has no closer; a root array or scalar is written as in §2.3.

**Arrays.** The type is chosen by the first rule that applies:

1. An empty array is `any`.
2. All elements are scalars or null: the type is `bool`, `int`, `float` (ints and floats mixed) or `string` if every non-null element is of that kind, with `?` if a null is present; otherwise (mixed kinds, or only nulls) `any`.
3. All elements are non-empty objects with the same set of keys, each key at most once, and every column — the values under one key — is either all scalars or null, or all objects that again satisfy this rule: a compound type with the first element's key order. A scalar column is typed as in rule 2; a column of objects is a nested field group.
4. Otherwise `any`, with nested objects and arrays written as in §4.4.

In a `float` array or column, integer-valued numbers are written without `.0`. Closers are written as `]`, or as `]N` when the writer is asked for counts. Indentation is two spaces per open block. An **untyped** variant, for the fewest characters, omits every field type in rule 3 and uses `any` in rule 2.

Reading LJON as JSON: a row becomes an object; `decimal` and `ISODATE` values become strings; of duplicate keys the last value is kept, at the position of the first.

---

## 11. Limitations

* No multi-line values; use `\n` in a quoted value.
* A nested field group cannot be null as a whole, and a row cannot hold an array; such data uses an `any` array.
* Type definitions cannot be imported from another document.

---

## 12. Changes from v0.2

* **Complete data model**: `any` arrays hold objects and arrays (§4.4); the root may be an array or a scalar (§2.3); keys and field names may be quoted (§3.1).
* **Null token `~`** in every value position. An empty cell in a row, which was null in v0.2, is now an error.
* **Nullability is explicit**: a typed element or field accepts null only with `?`.
* **Reserved characters are gone.** Bare values may contain `: ; [ ] < > #`; only a value that would be read as something else needs quotes (§4.5, §5.1).
* **Counted closers** `]N` (§4.2).
* **Types**: `any`, `decimal`, ranges, enums, nested field groups, untyped fields, aliases as field types, standalone type definitions (§6).
* **`ISODATE` is validated** (§5.6).
* **Canonical JSON mapping** (§10).

A v0.2 document is a valid v0.3 document with the same meaning unless it has an empty cell in a row, a bare value `~` (now null), or an `ISODATE` value outside §5.6.
