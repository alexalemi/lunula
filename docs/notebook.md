# Lunula notebooks

A notebook is an ordinary `.lun` file. `lunula notebook` shows it as a page of prose and cells, in the same look as the tour. The notebook is itself written in Lunula: the program is `tools/notebook.lun` and the page template is `tools/notebook-page.html`.

```
lunula notebook notes.lun                  # writes notes.html
lunula notebook notes.lun -o out.html      # one self-contained page
lunula notebook notes.lun --serve 7878     # live at http://127.0.0.1:7878/, rebuilt when the file is saved
lunula notebook notes/ --serve             # watch every .lun under notes/ and show the one saved last (port 7878)
```

## Writing one

- **Prose:** a top-level line starting with `;;` is markdown prose. The supported markdown is headings, paragraphs, `-`/`1.` lists, `*emphasis*`, `**strong**`, `` `code` ``, fenced code blocks, and `[links](https://…)`. Links with `javascript:` URLs are not made into links, and other HTML in prose is escaped. The first `# Heading` becomes the page title.
- **Hidden comments:** a single-`;` comment between forms is not shown. A comment at the end of a form's last line stays with its code.
- **Cells:** every top-level form is a cell. Cells run in order inside the `lunula` process with `eval`, in its single global environment, so a name a cell defines is visible to every cell after it. A cell that raises shows the error's message and kind; later cells still run.
- **Files:** cells run in the notebook's directory, so `(*slurp* "data.csv")` and `(import "lib.lun" :as m)` mean the files next to the notebook, wherever `lunula notebook` is run from.
- **Directives:** put one of these on the line above a form.
  - `;; @hide-code` folds the code away under a "Code" toggle.
  - `;; @hide-result` hides the output.
- **Percent cells:** if any line between forms is `;; %%`, a cell is instead the whole run of forms between boundaries. A boundary is a `;; %%` line, prose, or a directive. Every form in the cell runs, and the cell shows the last value. Single-`;` comments inside the cell are kept as part of its code.

## What a cell shows

A cell shows what it printed first, then its value or its error. A value of `nil` is not shown, and a cell that ends in `(def name ...)` shows the value it gave `name`; the REPL does the same. To hide a value, end the cell's last line with a lone `;`, as in Jupyter: `(load-data) ;` shows what the cell printed and any error, but not its value. `;; @hide-result` above a form hides everything it would show.

- **Table:** a vector of maps that all have the same keys, each a keyword or a string, is shown as a table, with one row per map. Columns come in the order the first map's keys print in. Numbers are right-aligned.
- **HTML:** a string tagged `#html` is shown as HTML, for example `#html "<b>bold</b>"`. This inserts the markup as is, scripts included, so open only notebooks you trust. A notebook already runs whatever code it contains.
- **Maps, sets and vectors** are shown as Lunula. Maps and sets are in order when their keys are all numbers, keywords, strings or vectors of numbers, and one too long for a line is laid out over several: a map with one key to a line, a vector of collections with one of them to a line.
- **Anything else** is shown as printed Lunula.

## Snapshot tests

`(test expr expected)` in a cell shows a verdict under it: ✓ when `expr` gives `expected` (an expression, or a value as it prints), ✗ with what it got and what was expected, and ○ with the value when `expected` is not written yet (`lunula test --accept notes.lun` fills those in). The header sums them up, for example "Tests: 3 passed, 1 failed." A failing test does not stop the notebook.

## The page

- **Highlighted:** code is coloured when the page is built: comments, strings, keywords, numbers and constants, special forms, and the name a `def` or `defn` defines.
- **Self-contained:** the page is a single file. The fonts come from Google Fonts; if they can't load, the page uses fallback fonts. The outputs baked into it were made when it was built.
- **A REPL in the browser:** if the WebAssembly build is found at build time, the page carries it (`web/lunula.js` in a checkout, built by `make install` when emscripten is there, or `share/lunula/lunula.js` when installed). The cells themselves are read-only, with the outputs from the build. The **Open REPL** button opens a drawer along the bottom; it first runs every cell, in order, in the browser, so the names the notebook defines are in scope, and then runs what you type there (Enter runs, Shift+Enter adds a line, ↑ and ↓ recall earlier inputs, Esc closes). An input that runs longer than 8 s is stopped, and the session restarts with the notebook and the inputs that had run. Restart starts over from the notebook. The browser cannot see your files, so the page carries the files the cells read while it was built (up to 8 MB in all) and writes them into the interpreter's memory first: a re-run cell can read those, but not a file no cell read at build time.
- **Static:** without the WebAssembly build the page is static, and its footer says so.
- **Live mode (`--serve`):** the server checks the file's modification time on each request and rebuilds the page when it changes. An open page checks `/version` and reloads itself. The server listens only on 127.0.0.1.

## What runs again

In live mode, saving the file runs only the cells that need it, as in clerk, and the page is the one that running the whole file afresh would give. The server prints how many it ran: `built notes.lun: ran 2 of 14 cells`. A cell runs again when:

- **its code changed.** Prose, comments, spacing and the `@hide` directives are not code.
- **something it depends on changed:** a name in its code that another cell defines, or that such a cell's functions and macros use in turn. If the cell that defines a name runs again and gives the same data, what depends on it stays as it is.
- **a file it read changed.** The server looks at the files that cells read with `*slurp*` or import, as well as at the notebook.
- **it did any other I/O:** the time, random numbers, a program run with `*sh*`, writing a file, and so on. Such a cell runs at every save. So does one that uses `eval`, and one that defines a name that another cell defines too.

A definition you delete is gone, and the cells that used it show an error. A file that cannot be read, because a parenthesis is missing, runs nothing and forgets nothing. Changing a cell with `defmethod`, `derive` or `defpromote` in it runs the whole notebook.

What is kept is in the server's memory, so starting the server runs every cell once; so does switching files when it is watching a directory. Two things do stay until it is started again: a built-in name that a cell redefined, and the names a library no longer defines. And a change to a library that another library imports is not seen.
