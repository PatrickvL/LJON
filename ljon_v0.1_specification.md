# LJON v0.1 — Line-based JSON-like Object Notation

## 1. Purpose and Philosophy

LJON (Line-based JSON-like Object Notation) is a **deterministic, line-oriented data format** designed for structured data that is:

* Human-readable and minimal
* Fully explicit with **no optional or ambiguous syntax**
* Streamable and parseable in a single pass
* Type-aware, with support for both basic and compound types
* Unopinionated about encoding, numeric precision, or date/time standards

**Design philosophy:**

* **Single meaning per symbol**: no optional whitespace or dual-purpose syntax
* **Line-oriented semantics**: line breaks define structure
* **Indentation is structural only**: never part of data
* **Aliases are explicit and controlled**: first-use binding, optional redefinition discouraged
* **Reserved characters are minimal and context-specific**

---

## 2. Core Entities

LJON has three structural entities:

1. **Objects** — hierarchical key/value pairs
2. **Arrays** — ordered collections of elements (basic or compound)
3. **Types** — predefined or compound, optionally aliased

---

## 3. Objects

### 3.1 Syntax

```
key:value
```

* `:` separates key and value
* Objects **cannot** have type declarations
* Objects may contain nested objects or arrays via **indentation**
* Objects are closed with a **semicolon (`;`)**

### 3.2 Indentation

* Structural only — zero or more spaces
* Must be consistent per block
* Leading spaces are **never part of the value**

### 3.3 Reserved Characters

```
: ; [ ] < > # 
```

* `,` is reserved **only inside compound-type arrays**
* Reserved characters in values must be **quoted**

### 3.4 Quoting

* Quotes are **allowed but discouraged**
* Required when:

  * Value starts with a space
  * Value contains reserved characters
* Quotes: `"`
* Escaping inside quotes: double quotes `""`

---

## 4. Arrays

### 4.1 Declaration

```
label<Type>:[
```

* `Type` is optional for compound arrays; required for typed arrays
* Closed with `]`
* Fish brackets `< >` must be attached to the label

### 4.2 Elements

* Indentation must be consistent
* Zero indentation allowed
* One element per line
* Comma-separated **only in compound-type arrays**

#### 4.2.1 Basic-Type Arrays

```
values<int>:[
1
2
3
]
```

* Each element is a single value
* No commas allowed

#### 4.2.2 Compound-Type Arrays

```
books<{id<int>,title<string>,author<string>}>:[
101,Dune,Frank Herbert
102,Foundation,Isaac Asimov
]
```

* Fields are **positional**
* Comma is reserved; quoted values required if comma appears in data

---

## 5. Types and Aliases

### 5.1 Predefined Types

* `int`, `float`, `string`, `bool`, `ISODATE` (common IEEE/date standards assumed)
* Types are **case-sensitive**

### 5.2 Compound Types

```
{field1<Type>,field2<Type>,...}
```

* Fields are comma-separated
* Field order is significant

### 5.3 Aliases

* Syntax for alias declaration on first use:

```
label:<Alias:Type>:value_or_array
```

* Alias becomes valid **from first encounter** until the end of the document, or until redefined
* Redefinition is **allowed but strongly discouraged**
* Aliases may refer to **compound or predefined types**
* **Alias names cannot equal predefined type names**

### 5.4 Usage after declaration

```
label:<Alias>:[ ... ]
```

* Alias reference reuses the type defined earlier

---

## 6. Null vs Empty String

* Absence of a key/value is interpreted as null
* Empty string is indicated explicitly via `""`
* This avoids introducing a separate null literal in the format

---

## 7. Comments

* Begin-of-line only, marked with `#`
* No end-of-line comments allowed
* Comments do not affect indentation or value parsing

---

## 8. Character Encoding

* Free choice, as long as reserved characters are available
* Any consequences of the chosen encoding are **outside the format scope**

---

## 9. Numeric and Date Semantics

* Numeric values follow common IEEE standards
* Date/time values follow widely used ISO-like conventions
* LJON does **not define encoding or precision**, leaving interpretation to consumers

---

## 10. Reserved Characters

| Context              | Reserved        |
| -------------------- | --------------- |
| Everywhere           | `: ; [ ] < > #` |
| Compound-type arrays | `,`             |

---

## 11. Objects and Duplicate Keys

* Duplicate keys are **allowed**
* Preserves order
* **Discouraged**, as parsing complexity increases for consumers

---

## 12. EBNF Grammar (v0.1)

```ebnf
LJON            = { statement } ;

statement       = object_entry | object_block | array_entry ;

object_entry    = key ":" value newline ;

object_block    = key newline
                  indent { statement }
                  dedent ";" newline ;

array_entry     = key [ type_or_alias ] ":" "[" newline
                  indent array_elements
                  dedent "]" newline ;

array_elements  = basic_array | compound_array ;

basic_array     = { value newline } ;

compound_array  = { compound_row newline } ;

compound_row    = value "," value { "," value } ;

key             = identifier ;

value           = quoted_value | bare_value ;

bare_value      = { character - reserved } ;

quoted_value    = '"' { quoted_char } '"' ;

quoted_char     = '""' | character ;

type_or_alias   = "<" ( alias_definition | alias_reference | predefined_type | compound_type ) ">" ;

alias_definition = identifier ":" ( predefined_type | compound_type ) ;

alias_reference  = identifier ; (* must have been defined earlier *)

compound_type   = "{" field { "," field } "}" ;

field           = identifier "<" predefined_type ">" ;

predefined_type = "int" | "float" | "string" | "bool" | "ISODATE" ;

identifier      = letter { letter | digit | '_' } ; (* alias names cannot equal predefined types *)

reserved        = ':' | ';' | '[' | ']' | '<' | '>' | '#' 
                | ',' (* only in compound-type arrays *) ;

newline         = '\n' ;
indent          = ? increase in leading spaces ? ;
dedent          = ? decrease in leading spaces ? ;
```

---

## 13. Design Considerations and Open Decisions

* **Deterministic parsing**: single-pass, linear, minimal context
* **Strict explicit closures**: `;` for objects, `]` for arrays
* **Minimal reserved characters**
* **Alias system**: first-use declaration, optional redefinition, no collision with predefined types
* **Duplicate keys**: allowed, discouraged
* **Null handling**: absence = null, empty string = `""`
* **Comments**: hash only, begin-of-line
* **Encoding**: user-chosen, format-agnostic
* **Numeric/Date standards**: consumer interpretation, commonly used standards assumed

**Frozen decisions for v0.1:**

* Nested compound types are discouraged for arrays; not required
* Multiline values not allowed
* Encoding is format-agnostic
* Comments restricted to begin-of-line only

---

This **v0.1 specification** reflects all the rules, alias semantics, reserved characters, quoting, array/object behavior, and design philosophy we’ve agreed upon.
