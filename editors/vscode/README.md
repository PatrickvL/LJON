# LJON for Visual Studio Code

Syntax highlighting, `#` comment toggling, bracket matching and indentation
hints for `.ljon` files (LJON v0.3).

**Status: untested in an editor.** The grammar's line patterns were checked by
script against `example.ljon` (each line is claimed by the intended rule); the
extension has not been loaded in VS Code, and it is not published.

To try it, link this directory into your extensions folder (run from the repository root) and reload the window:

```bash
ln -s "$PWD/editors/vscode" ~/.vscode/extensions/ljon-0.3.0
```

The TextMate grammar (`syntaxes/ljon.tmLanguage.json`) can also be used by
other editors that read that format.

Known limits: a TextMate grammar does not track which block a line is in, so
elements of a `<string>` array that look like numbers, `true`, `false` or `~`
are coloured as such, and an array element that contains `:` after an
identifier is coloured as an entry.
