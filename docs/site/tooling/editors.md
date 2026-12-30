# Editors

With Eider support, your editor shows errors while you type, completes names, jumps to definitions, renames safely and applies the
compiler's fixes. Two parts give you that:

- **eider-analyzer**, a language server: errors, completion, navigation, renaming and formatting.
- **tree-sitter-eider**, a grammar: colours, folding and indentation.

| Editor | What you get today |
|---|---|
| [Neovim](#neovim) | both |
| [Helix](#helix) | the language server |
| [VS Code](#vs-code) | no extension yet |
| [Claude Code](#claude-code) | the language server, as a plugin |
| [another editor](#another-editor) | the language server, if the editor can start one |

Both parts are alpha, and there is nothing to download ready-made: you build them once.

## Build the language server

You need [Eider](../guide/getting-started.md#install) and clang 17 or newer.

```sh
git clone https://github.com/eider-lang/eider-analyzer.git ~/eider-analyzer
cd ~/eider-analyzer
sh scripts/build.sh
target/bin/eider-analyzer --version
```

Leave the program in `target/bin`: it finds the standard library beside it. It works with the Eider series it was built with, so after you
move to a new minor version of Eider, run `git pull` and build again.

## Neovim

For Neovim 0.11 or newer. Put this in your configuration, with LazyVim in any plugin spec file:

```text
vim.filetype.add({ extension = { ei = "eider" } })
vim.lsp.config("eider_analyzer", {
  cmd = { vim.fn.expand("~/eider-analyzer/target/bin/eider-analyzer") },
  filetypes = { "eider" },
  root_markers = { "eider.toml", ".git" },
})
vim.lsp.enable("eider_analyzer")
```

Open a `.ei` file with a mistake in it: the error appears at its line. `:checkhealth vim.lsp` shows if the server runs.

To format when you save:

```text
vim.api.nvim_create_autocmd("BufWritePre", {
  pattern = "*.ei",
  callback = function() vim.lsp.buf.format() end,
})
```

### Colours, folding and indentation

This needs Node, a C compiler, and nvim-treesitter on its `main` branch.

1. Get the grammar and its command-line tool:

   ```sh
   git clone https://github.com/eider-lang/tree-sitter-eider.git ~/tree-sitter-eider
   cd ~/tree-sitter-eider
   npm install
   export PATH="$PWD/node_modules/.bin:$PATH"    # for the shell that starts Neovim in step 3
   ```

2. Add this to your configuration. LazyVim does the second half by itself:

   ```text
   vim.api.nvim_create_autocmd("User", {
     pattern = "TSUpdate",
     callback = function()
       require("nvim-treesitter.parsers").eider = {
         install_info = { path = "~/tree-sitter-eider", queries = "queries" },
         tier = 2,
       }
     end,
   })

   vim.api.nvim_create_autocmd("FileType", {
     pattern = "eider",
     callback = function()
       vim.treesitter.start()
       vim.wo[0][0].foldexpr = "v:lua.vim.treesitter.foldexpr()"
       vim.wo[0][0].foldmethod = "expr"
       vim.bo.indentexpr = "v:lua.require'nvim-treesitter'.indentexpr()"
       vim.bo.commentstring = "// %s"
     end,
   })
   ```

3. Start Neovim and run `:TSInstall eider`. After an update of the grammar, run `:TSInstall! eider`.

## Helix

Add this to `languages.toml` in Helix's configuration directory, with the full path of the server:

```toml
[language-server.eider-analyzer]
command = "/home/me/eider-analyzer/target/bin/eider-analyzer"

[[language]]
name = "eider"
scope = "source.eider"
file-types = ["ei"]
roots = ["eider.toml"]
comment-token = "//"
indent = { tab-width = 4, unit = "    " }
language-servers = ["eider-analyzer"]
```

## VS Code

There is no extension yet. Until there is one, keep a terminal open beside the code: `eider test --watch` or `eider run --watch` shows the
errors each time you save, and `eider fmt --write .` formats the files. The language server works with VS Code, but it needs a small
extension that starts it.

## Claude Code

The repository of eider-analyzer is also a plugin for Claude Code. It gives it the errors after each edit, definitions, references and
types.

1. In `.claude-plugin/marketplace.json` of your clone, set `command` to the full path of `target/bin/eider-analyzer`, and `EIDER_ROOT` to
   the directory of your Eider. `eider toolchain show` prints that directory.
2. Install the plugin, then restart Claude Code:

   ```sh
   claude plugin marketplace add ~/eider-analyzer
   claude plugin install eider-lsp@eider
   ```

## Another editor

Any editor that can start a language server works. Tell it to run `eider-analyzer`, without arguments, for `*.ei` files. It talks LSP 3.17
over standard input and output. If you move the program out of `target/bin`, set `EIDER_ROOT` to the directory of your Eider.

## What the language server does

| You want to | You get |
|---|---|
| see mistakes | the compiler's errors, with their help, also for text that you have not saved |
| fix them | the compiler's fix as a quick fix, and the missing cases of a `match` |
| write | completion, the parameters of the function you are calling, formatting |
| find your way | definition, references, an outline, and a search over all names in the workspace |
| understand | the type and signature under the cursor; hints for types, parameter names and the capabilities that a call needs |
| rename | a name in every file that uses it. It is refused, with the reason, if the program would not compile afterwards |
| move a file | the imports in the other files follow, if the editor tells the server about it |
| run tests | `Run test` and `Debug test` above each test, and `Debug` above `main` |

If the capability hints are too much, set `capabilityHints` to `false` in the server's `initializationOptions`.

The lenses need a few lines in the editor's configuration.
[eider-analyzer's reference](https://github.com/eider-lang/eider-analyzer/blob/main/docs/reference.md#debugging) has them for `Debug`, for
Neovim and VS Code. `Run test` is the command `eider.runTest`, for which the editor runs `eider test <file> --filter <name>`. The debugger
is `lldb-dap`; this part has not been tried with it yet.

Not possible today: renaming an import's `as` name, a directory of
modules, or a name across packages that are not open together.

## When it doesn't work

- **No errors, no completion**: check that the file type is set for `.ei`, and that the path of the server is right. Run it with
  `--version` in a terminal.
- **It worked before you updated Eider**: build the server again.
- **The errors look wrong**: compare with `eider check`. Both use the same compiler, so if they differ, please
  [report it](https://github.com/eider-lang/eider-analyzer/issues).

## Next

- [Build, run and check](compiler.md): the same checks in a terminal, and as JSON for your own tools.
- [Debugging](../guide/debugging.md): gdb and lldb.
- [tree-sitter-eider](https://github.com/eider-lang/tree-sitter-eider): what the grammar covers, and its text objects.
