# LJON v0.2 — Line-based JSON-like Object Notation

## 1. Purpose and Philosophy

LJON (Line-based JSON-like Object Notation) is a **deterministic, line-oriented data format** for structured data that is:

* Human-readable and minimal
* Fully explicit: every document has exactly one reading, and every malformed document is an error
* Streamable and parseable in a single pass, one line at a time
* Type-aware, with typed arrays of scalars and of flat records

**Design philosophy:**

* **One statement per line**: a line is a comment, an entry, an opener, an element or a closer
* **Explicit closers define structure**: `;` closes an object, `]` closes an array
* **Indentation carries no meaning**: leading whitespace is cosmetic and never part of data
* **No optional whitespace inside a statement**: a space after `:` or around `,` is an error
* **Errors, not guesses**: a parser never repairs, truncates or reinterprets input

The keywords MUST, MUST NOT and MAY are used as in RFC 2119.

---

## 2. Document Structure

### 2.1 Encoding

* A document is **UTF-8** text. Invalid UTF-8 is an error anywhere in the document, including comments.
* A byte order mark is **not** allowed.

### 2.2 Lines

* Lines end with LF (`\n`). A CR immediately before the LF is part of the line ending (CRLF) and is ignored. A CR anywhere else is an ordinary control character.
* The last line MAY omit its line ending.
* **Leading whitespace** (spaces and tabs) of every line is removed before the line is interpreted.
* A line that is then empty is a **blank line** and is ignored everywhere.
* A line that then starts with `#` is a **comment** and is ignored everywhere (see §8).
* Any other line MUST NOT end with a space or tab.

### 2.3 Root

A document is the body of one unnamed **root object**: a sequence of statements (§3). The root object is not closed with `;`. An empty document is an empty root object.

---

## 3. Objects

An object is an ordered sequence of statements. There are three kinds:

| Statement | Form | Meaning |
| --- | --- | --- |
| Entry | `key:value` | a scalar value (§5) |
| Object block | `key:` … `;` | a nested object |
| Array block | `key<Type>:[` … `]` | a typed array (§4) |

```
title:My Application
database:
  host:localhost
  port:5432
;
```

* A **key** is an identifier: `[A-Za-z_][A-Za-z0-9_]*`. It is followed immediately by `:` or `<`.
* An object block opens with `key:` and nothing after the colon. It is closed by a line holding only `;`.
* An empty object is an opener directly followed by its closer.
* Objects have no type declaration; `key<Type>:` followed by anything other than `[` is an error.
* A `;` or `]` with nothing open to close is an error. A block still open at the end of the document is an error.

### 3.1 Duplicate Keys

* Duplicate keys are **allowed** and every entry is kept, in document order.
* They are discouraged. An API that looks up a single value by key returns the **last** entry.

---

## 4. Arrays

### 4.1 Declaration

```
key<Type>:[
```

* A type declaration is **required**; `key:[` is an error.
* The opener is followed by one element per line and closed by a line holding only `]`.
* An array with no elements is an opener directly followed by its closer.
* Arrays hold scalars or rows of scalars. An array cannot contain arrays or nested objects.

### 4.2 Basic-Type Arrays

`Type` is a predefined type (§6.1). Each element line is one scalar of that type.

```
values<int>:[
1
2
3
]
```

* The comma has no special meaning here: `a,b` in a `<string>` array is one element.
* A basic-type array cannot contain null (§7).

### 4.3 Compound-Type Arrays

`Type` is a compound type (§6.2). Each element line is a **row**: one value per field, in field order, separated by `,`.

```
books<{id<int>,title<string>,author<string>}>:[
101,Dune,Frank Herbert
102,"Smith, John",
]
```

* A row MUST have exactly as many fields as the type declares. Too few or too many is an error.
* An **empty field** (nothing between the separators) is null (§7).
* A field value containing `,` MUST be quoted.
* No whitespace is allowed around `,`; it would be leading or trailing whitespace of a value (§5.1).
* Each row is read as an object whose keys are the field names.

---

## 5. Scalar Values

A scalar is written **bare** or **quoted**.

### 5.1 Bare Values

A bare value is one or more characters and

* MUST NOT start or end with a space or tab,
* MUST NOT start with `"`,
* MUST NOT contain a reserved character (§9) or a control character (U+0000–U+001F, U+007F).

Spaces inside a bare value are part of it: `title:My Application` holds `My Application`. A backslash in a bare value is an ordinary character.

### 5.2 Quoted Values

A quoted value starts with `"` and ends with the matching `"`, which MUST be the last character of the value. Any text is allowed inside, with these rules:

| Written | Means |
| --- | --- |
| `""` | `"` |
| `\\` | `\` |
| `\n` | line feed |
| `\r` | carriage return |
| `\t` | tab |
| `\uXXXX` | the code point U+XXXX (exactly four hexadecimal digits, no surrogates) |

* Any other use of `\` is an error.
* A raw control character inside quotes is an error; use an escape.
* A quoted value never continues on the next line.
* Quotes are **required** when a value is empty, starts or ends with whitespace, starts with `"`, or contains a reserved or control character. They are otherwise discouraged, except where §5.3 needs them to keep a string a string.

### 5.3 The Type of an Entry Value

Object entries have no type declaration; the type follows from the text:

1. A **quoted** value is a `string`.
2. Otherwise `true` and `false` are `bool`.
3. Otherwise text matching `int` (§5.5) is an `int`.
4. Otherwise text matching `float` (§5.5) is a `float`.
5. Otherwise it is a `string`.

So `version:1` is an int, `version:"1"` and `zip:01234` are strings, and `ip:192.168.1.10` is a string.

### 5.4 The Type of an Element or Field Value

In an array the **declared type decides**; nothing is inferred:

| Declared | Accepts | Result |
| --- | --- | --- |
| `string` | any bare or quoted value | string — `123` and `true` stay text |
| `ISODATE` | any bare or quoted value | string (see §6.1) |
| `int` | bare text matching `int` | int |
| `float` | bare text matching `int` or `float` | float |
| `bool` | bare `true` or `false` | bool |

Anything else, including a quoted value where a number or bool is declared, is an error.

### 5.5 Numbers

```
int   = [ "-" ] ( "0" | nonzero { digit } )
float = int ( frac [ exp ] | exp )
frac  = "." digit { digit }
exp   = ( "e" | "E" ) [ "+" | "-" ] digit { digit }
```

* No leading `+`, no leading zeros, no bare `.5` or `1.`; such text is a string in an entry and an error where a number is declared.
* An `int` MUST fit a signed 64-bit integer; otherwise it is an error (it is not converted to a float).
* A `float` is an IEEE 754 binary64 value. A magnitude too large for binary64 is an error. There is no syntax for infinity or NaN.

---

## 6. Types and Aliases

### 6.1 Predefined Types

`int`, `float`, `string`, `bool`, `ISODATE`. Type names are case-sensitive.

`ISODATE` marks a value as a date or time in an ISO 8601-style notation. LJON carries the text unchanged and does not validate it; interpretation is left to the consumer. A time containing `:` needs quotes.

### 6.2 Compound Types

```
{field1<Type>,field2<Type>,...}
```

* One or more fields, comma-separated, no whitespace. Field order is significant.
* A field name is an identifier and MUST be unique within the type.
* A field type MUST be a **predefined** type. Compound types and aliases cannot be nested in a field.

### 6.3 Aliases

A type declaration takes one of four forms:

| Form | Meaning |
| --- | --- |
| `key<int>:[` | predefined type |
| `key<{id<int>,name<string>}>:[` | compound type |
| `key<Alias:Type>:[` | defines `Alias` as `Type` (predefined or compound) and uses it |
| `key<Alias>:[` | uses a previously defined alias |

* An alias name is an identifier and MUST NOT be a predefined type name.
* An alias is valid from the line that defines it to the end of the document, at any nesting depth.
* An alias cannot be defined in terms of another alias.
* Using an undefined alias is an error.
* Redefinition is **allowed but strongly discouraged**; it applies from the redefining line on.

---

## 7. Null and Empty String

* There is no null literal.
* In an object, null is expressed by **leaving the key out**.
* In a compound row, null is an **empty field**.
* An empty string is always written `""`.
* A basic-type array cannot hold null, and a row of a single-field compound type cannot be null (the line would be blank).

---

## 8. Comments

* A comment is a line whose first non-whitespace character is `#`. It may appear anywhere, including inside arrays.
* There are no end-of-line comments: `#` is a reserved character, so `a:1 # note` is an error.

---

## 9. Reserved Characters

| Context | Reserved |
| --- | --- |
| Every bare value | `: ; [ ] < > #` |
| Field values in compound-type rows | additionally `,` |

A value containing a reserved character MUST be quoted.

---

## 10. Errors

A conforming parser MUST reject every document that violates this specification and SHOULD report the line number. It MUST NOT return partial data for a rejected document. In particular it MUST NOT drop the rest of a value, skip a malformed row, or stop reading at an unexpected closer.

A parser MAY limit nesting depth and MUST report exceeding its limit as an error.

---

## 11. Grammar (v0.2)

The grammar applies after the line processing of §2.2: leading whitespace is removed, and blank and comment lines are dropped. `NL` is the line ending.

```ebnf
document        = { statement } ;

statement       = entry | object_block | array_block ;

entry           = key ":" value NL ;

object_block    = key ":" NL
                  { statement }
                  ";" NL ;

array_block     = key "<" type ">" ":" "[" NL
                  { element NL }
                  "]" NL ;

element         = value                        (* basic-type array *)
                | field { "," field } ;        (* compound-type array: one per declared field *)

field           = [ value ] ;                  (* empty = null *)

type            = predefined_type
                | compound_type
                | alias ":" ( predefined_type | compound_type )    (* definition *)
                | alias ;                                          (* reference *)

compound_type   = "{" field_decl { "," field_decl } "}" ;
field_decl      = identifier "<" predefined_type ">" ;
predefined_type = "int" | "float" | "string" | "bool" | "ISODATE" ;

key             = identifier ;
alias           = identifier ;                 (* not a predefined type name *)
identifier      = ( letter | "_" ) { letter | digit | "_" } ;
letter          = "A".."Z" | "a".."z" ;
digit           = "0".."9" ;

value           = quoted_value | bare_value ;
bare_value      = bare_char { bare_char } ;    (* no leading/trailing space or tab, no leading '"' *)
bare_char       = ? any character except control characters and reserved ? ;
quoted_value    = '"' { quoted_char } '"' ;
quoted_char     = '""' | "\\" | "\n" | "\r" | "\t" | "\u" hex hex hex hex
                | ? any character except '"', "\" and control characters ? ;
hex             = digit | "A".."F" | "a".."f" ;

reserved        = ":" | ";" | "[" | "]" | "<" | ">" | "#"
                | "," (* only in compound-type rows *) ;
```

---

## 12. Limitations (by design in v0.2)

* No multi-line values; use `\n` in a quoted value.
* No arrays of arrays, and no objects or arrays inside a row.
* No null in a basic-type array.
* Keys are ASCII identifiers.
* `ISODATE` is not validated.

---

## 13. Changes from v0.1

v0.1 contradicted itself in several places; v0.2 resolves each one. The `example.ljon` that shipped with v0.1 is still a valid v0.2 document.

* **Structure**: closers alone define structure. v0.1 required both indentation and closers and also allowed zero indentation.
* **Array and alias syntax**: one form, `key<Type>:[`. The `label:<Alias:Type>:` form of v0.1 §5.3 is gone, and the grammar now matches the examples (`key:` opens an object).
* **Types are always required for arrays**; "optional for compound arrays" is gone.
* **Value typing** is specified (§5.3, §5.4); v0.1 left it to the parser.
* **Escapes** `\\ \n \r \t \uXXXX` were added inside quoted values, so a string can hold a line break. A backslash inside quotes must now be written `\\`.
* **Null in rows** is an empty field; row length is checked.
* **Encoding** is UTF-8; v0.1 left it open.
* **Whitespace rules** are explicit: none after `:`, none around `,`, none at the end of a line.
* **Compound types** may have a single field, and field types are limited to predefined types.
* Numeric syntax and range are defined (§5.5).
