# Grammar

This page is the whole syntax of Eider in one place, for writing a tool that reads Eider (an editor mode, a
formatter, a code generator) or settling exactly what is accepted. To learn a construct, use the page that explains it:
[Items](items.md), [Types](types.md), [Statements](statements.md), [Expressions](expressions.md),
[Patterns](patterns.md); or start with [the tour](../guide/tour.md).

The notation is EBNF. A rule such as

```text
label = IDENT ":"
```

says that a label is a name followed by a colon. `{ x }` is zero or more, `[ x ]` optional, `|` separates
alternatives, and `"..."` is text written as it stands. Names in capitals (`IDENT`, `INT`) are tokens, defined in
[Lexical structure](lexical.md). Rules beyond the grammar are noted after each part and described on the other pages.

## Newlines

`NL` is a newline token (a run of blank lines is one). Statements and items are separated
by `sep`. The parser skips newlines in these places, which the grammar below doesn't
repeat: after a binary operator, after `=` in `let`, assignments and `type` (not in
`const`), after `=>`, after `,` and after the opening bracket in every comma-separated list
and in record bodies, before the closing bracket of such a list, before `->` and `uses` in a
function signature, before the `{` of a function, `impl` or `trait` body, before `else`,
between match arms, after `|...|` of a closure and after `unsafe`, and before a line that
starts with `.` in a postfix chain or with one of `&& == != <= >= + / % ^ << >> +% -% *%` after an
operand. The `{` of `if`, `while`, `for` and `match` must be on
the line of the condition or scrutinee.

```text
sep = NL | ";"
```

## Items

```text
file        = { sep } { attrs item { sep } }
attrs       = { "@" "[" attribute { "," attribute } [","] "]" { NEWLINE } }
attribute   = IDENT ["." IDENT] [ "(" [ attr_arg { "," attr_arg } [","] ] ")" ]
attr_arg    = IDENT ["=" expr] | string
item        = import | module_line
            | [vis] type_item
            | [vis] attr_item
            | [vis] fn_item
            | [vis] "gen" fn_item
            | [vis] "unsafe" fn_item
            | [vis] "extern" "\"c\"" fn_signature
            | [vis] "export" fn_item
            | [vis] const_item
            | [vis] trait_item
            | impl_item
            | test_item
vis         = "pub" ["(" "pkg" ")"]

import      = "import" mpath ["as" IDENT]
            | "import" IDENT "=" "comptime" expr          (* a generated module *)
            | "import" mpath "." "{" member { "," member } [","] "}"
            | "import" string ["as" IDENT]                    (deprecated)
member      = mpath ["as" IDENT]
mpath       = IDENT { "." IDENT }
module_line = "module" IDENT { "." IDENT }

generics    = "[" gparam { "," gparam } "]"
gparam      = IDENT [":" path { "+" path }] | "uses" IDENT
path        = IDENT ["." IDENT]

type_item   = "type" IDENT [generics] "=" ( record_body | variants | ["distinct"] type [range] )
range       = "range" int_bound "..=" int_bound
record_body = "{" [ field { fsep field } [fsep] ] "}"     fsep = "," | NL
field       = attrs IDENT ":" type
variants    = variant { "|" variant }
variant     = "|" attrs IDENT [ "(" [ vfield { "," vfield } [","] ] ")" ]
attr_item   = "attr" IDENT "{" [ attr_key { "," attr_key } [","] ] "}"
attr_key    = IDENT ":" type ["=" expr]
vfield      = [IDENT ":"] type

fn_item      = fn_signature block
fn_signature = "fn" IDENT [generics] "(" [ param { "," param } [","] ] ")"
               ["->" type] ["uses" cap { "," cap }]
cap         = IDENT ["." IDENT]
param        = attrs ["inout"] "self" | attrs ["inout"] IDENT ":" type ["=" expr]

const_item  = "const" IDENT ":" type "=" ["comptime"] expr
trait_item  = "trait" IDENT "{" { sep } { trait_member { sep } } "}"
trait_member = attrs fn_signature [block] | "type" IDENT
impl_item   = "impl" [generics] type ["for" type] "{" { sep } { impl_member { sep } } "}"
impl_member = attrs fn_item | attrs [vis] const_item | "type" IDENT "=" type
test_item   = "test" string block
```

- `comptime for x in fields(T) { ... }`, `comptime for v in variants(T) { ... }` and
  `comptime for m in methods(T) { ... }` are
  statements (and, over `fields`, the only argument of a constructor call or of `x.[m](...)`,
  the call of the method `m` names: one argument per field or parameter); `comptime if` is an `if` whose condition is evaluated
  while checking; `x.[f]`
  reads the field a `comptime for` variable names; `attr[A](x)` and `has_attr[A](x)` read
  attributes (`attr` and `has_attr` followed by `[`); see [Comptime reflection](reflection.md).
- `gen fn` declares a [generator](generators.md), in whose body `yield expr` is a statement;
  `gen` and `yield` are words only there.
- `attr` is not a keyword: it starts an `attr_item` only when an identifier and `{` follow
  it at the start of an item. Attributes go before `type`, `attr`, `fn`, `const`, `trait`
  and `impl` items (not `import`, `module` or `test`); see [Attributes](attributes.md).
- `variants` is written with a leading `|` before every variant, the first included
  (`type A = X | Y` is E0001 "expected `|`"; `type A = X` is an alias of `X`). Variants may
  be on separate lines.
- In a `type_item` the generics take no bounds (E0001). The `type` alternative is a type
  alias; it can't start with `{` or `|`. With `distinct` it declares a
  [distinct type](types.md#distinct-types); `distinct` is a word only there. `range` (a word
  only after a distinct type's base, on the same line) gives it a
  [range](types.md#range-types).
- In `impl T for U`, `T` is the trait: a name, or a name with type arguments
  (`From[E]`); `impl` without `for` is inherent. `pub` doesn't apply to `impl` or `test`
  (E0001).
- `extern "c"` declares a function without a body (a body is E0001); the ABI string must be
  exactly `"c"`. In a trait, a method with a body is a
  [default method](traits.md), which an impl may leave out.
- The `self` parameter has no type; it is the receiver (`Self`).
- `export fn` is always public (`pub export fn` is accepted and means the same).
- Methods in an `impl` or `trait` are written without `pub`: they have their type's
  visibility. A `const` in an impl takes `pub` or `pub(pkg)` as one of the module does; it is
  accepted only in `impl Name`, not in a trait impl, a generic impl or `impl Name[T]` (E0001).

## Types

```text
type     = "fn" "(" [ ["inout"] type { "," ["inout"] type } [","] ] ")" ["->" type]
                ["uses" IDENT { "+" IDENT }]
         | "[" type ";" INT "]"
         | "(" ")"
         | "(" type "," ")"
         | "(" type { "," type } [","] ")"
         | "dyn" path
         | path [ "[" type { "," type } "]" ]
```

- `(T)` is `T`; a tuple of one element needs the trailing comma.
- The array length is an integer literal.
- `inout` is a parameter mode, not a type: anywhere else in a type it is E0302.
- At most 31 parameters of a fn type can be `inout`.
- A `uses` after a fn type lists the capabilities it carries, joined with `+`. In the result
  type of a `fn` declaration the `uses` belongs to the declaration, not to that fn type.
  In a declaration's `uses`, the name of a bounded type parameter (`uses R`, `uses R.read`)
  stands for what its implementation needs.
  `uses E` among the generics is a capability parameter; see
  [Capabilities](capabilities.md#function-types-and-capability-parameters).

## Statements

```text
block      = "{" { sep } [ stmt { sep { sep } stmt } ] { sep } "}"
stmt       = let_stmt
           | [label] while_stmt
           | [label] for_stmt
           | "return" [expr]
           | "break" [IDENT]
           | "continue" [IDENT]
           | "assert" expr ["," expr]
           | ("defer" | "errdefer") stmt
           | "yield" expr                                 (only in a `gen fn`)
           | expr [assign_op expr]

label      = IDENT ":"
let_stmt   = "let" ["mut"] IDENT [":" type] "=" expr
           | "let" pattern "=" expr ["else" block]
           | "let" ["mut"] "(" pattern_list ")" "=" expr
assign_op  = "=" | "+=" | "-=" | "*=" | "/=" | "%=" | "&=" | "|=" | "^=" | "<<=" | ">>="

while_stmt = "while" expr block
           | "while" "let" pattern "=" expr block
for_stmt   = "for" IDENT "in" expr ".." expr block
           | "for" IDENT "in" expr block
           | "for" "(" pattern_list ")" "in" expr block
```

- Two statements on one line need `;` between them.
- `mut` after `let` is a contextual word: it is read as "mutable" only when a name follows
  (`let mut x = 1`); `let mut = 1` declares `mut`. In the tuple form, `let mut (a, b)` is
  not accepted: write `let (mut a, mut b)`.
- A label is recognized only when an identifier, `:` and `for` or `while` follow each other
  at the start of a statement. The identifier after `break`/`continue` must be on the same
  line.
- `return` takes a value unless a newline, `;` or `}` follows it.
- `while let P = e { A }` means `while true { match e { P => { A } _ => { break } } }`.
- The assignment target must be a place: a variable, field or element (E0303); assignment is not an
  expression.

## Expressions

One rule per precedence level, loosest first.

```text
expr      = or_expr
or_expr   = and_expr { "||" and_expr }
and_expr  = cmp_expr { "&&" cmp_expr }
cmp_expr  = bor_expr { ("==" | "!=" | "<" | "<=" | ">" | ">=") bor_expr }
bor_expr  = bxor_expr { "|" bxor_expr }
bxor_expr = band_expr { "^" band_expr }
band_expr = shift_expr { "&" shift_expr }
shift_expr = add_expr { ("<<" | ">>") add_expr }
add_expr  = mul_expr { ("+" | "-" | "+%" | "-%") mul_expr }
mul_expr  = cast_expr { ("*" | "/" | "%" | "*%") cast_expr }
cast_expr = unary { "as" type }
unary     = ("-" | "!" | "~") unary | postfix

postfix   = primary { type_args call_args | call_args | "." (IDENT | INT) [call_args] | "[" expr "]" | "?" }
type_args = "[" type { "," type } "]"      (only after a path, and only when `(` follows the `]`)
call_args = "(" [ arg { "," arg } [","] ] ")"
arg       = [IDENT "="] ["inout"] expr          (IDENT "=" names a parameter: "Default and named arguments")

primary   = INT | FLOAT | string | BYTES | "true" | "false"
          | "(" ")" | "(" expr ")" | "(" expr "," [ expr { "," expr } [","] ] ")"
          | "[" "]" | "[" expr { "," expr } [","] "]" | "[" expr ";" INT "]"
          | "List" "[" [ expr { "," expr } [","] ] "]"
          | block
          | "unsafe" block
          | closure
          | if_expr
          | match_expr
          | path

closure    = "|" [ cparam { "," cparam } ] "|" ["->" type] expr
           | "||" ["->" type] expr
cparam     = ["inout"] IDENT [":" type]

if_expr    = "if" expr block ["else" (block | if_expr)]
           | "if" "let" pattern "=" expr block ["else" (block | if_expr)]
match_expr = "match" expr "{" { NL | "," } { arm { NL | "," } } "}"
arm        = pattern { "|" pattern } ["if" expr] "=>"
             ( expr | "return" [expr] | "break" [IDENT] | "continue" [IDENT] | "assert" expr ["," expr] )
```

- The bitwise levels are not ranked against the others: an operand of `|`, `^`, `&`, `<<`
  or `>>` that is an unparenthesized operation of another group, and an operand of a
  comparison that is an unparenthesized `|`, `^` or `&`, are E0002. A shift may be an
  operand of `|`, `^`, `&`, and a comparison may compare shifts (see
  [Expressions](expressions.md#bitwise-operators-need-parentheses)).
- A call `( ... )` may only follow a `path` (a name or `alias.name`), which may carry
  `[type, ...]` type arguments (`[` starts them only if the matching `]` is followed by `(`;
  `xs[i](3)` is an index, then E0001): any other callee is
  E0001 "only named functions can be called". After `.`, a name followed by `(`, or by
  `[type, ...]` type arguments and `(`, is a method call; otherwise a field. An `INT` after `.` is a tuple element (`t.0`).
- In a postfix chain, a newline followed by a line starting with `.` continues the chain.
- `path` is `IDENT`, `alias.IDENT` when `alias` is an import alias of the file, or
  `ns.module.IDENT` when `ns` is a package namespace the file imports (`import std`); any
  other `a.b` is a field access. Inside an import's `{ }`, newlines are skipped. `import
  std.*` and `from` after an import path are E0001 (no wildcard or `from` imports). `null` in an expression is E0402.
- `[x; N]` needs an integer literal N of at least 1.
- `let P = e else { E }` (P starts with a name followed by `(`, `{` or `.`, or with `(`; `else` on
  the line of the expression) means, with the statements after it in its block `R`,
  `match e { P => { R } _ => { E } }`; `E` must leave the block (E0120).
- `if let P = e { A } else { B }` means `match e { P => { A } _ => { B } }` (with an
  empty `B` when there is no `else`).
- `if`, `match`, blocks and `unsafe` blocks are allowed only as a statement, a final expression, a call argument, or the right side of
  `let`, `=` and `return` (E0103).

## Patterns

```text
pattern      = INT | "-" INT | string | "true" | "false"
             | int_bound "..=" int_bound
             | "_"
             | "mut" IDENT
             | path { "." IDENT } [ "(" [ pattern_list ] ")" ]
             | path { "." IDENT } "{" [ field_pat { "," field_pat } [","] ] [ ".." ] "}"
             | "(" [ pattern_list ] ")"
pattern_list = pattern { "," pattern } [","]
int_bound    = INT | "-" INT
field_pat    = IDENT [ ":" pattern ]
```

- `(p)` is `p`; `()` is the unit pattern; `(p,)` a one-element tuple.
- `mut` is contextual here too: `mut` followed by a name.
- In `a.b.C`, only the last segment is kept (`Shape.Circle(r)` is `Circle(r)`), unless the
  segment before it is a type with a constant of that name (`u32.MAX`, `time.Span.ZERO`).
- Or-patterns (`p | q`) and guards (`p if cond`) exist only at the top of a match arm.

## Item recognition and error recovery

After a syntax error, the compiler skips to the next statement or item and goes on, so every
syntax error of a file is reported. A token starts an item when it is `fn` followed by a
name, `unsafe` followed by `fn`, or one of `type`, `const`, `trait`, `impl`, `import`,
`test`, `pub`, `extern`, `export`, `module`. Anything else at the top level is E0001
"expected `fn`, `type`, `const`, `trait`, `impl`, `import` or `test`".
