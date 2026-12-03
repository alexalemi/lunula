# Lunula notebooks

A notebook is an ordinary `.lun` file. `lunula --notebook` shows it as a page of prose and cells, in the same look as the tour. The notebook is itself written in Lunula: the program is `tools/notebook.lun` and the page template is `tools/notebook-page.html`.

```
lunula --notebook notes.lun                  # writes notes.html
lunula --notebook notes.lun -o out.html      # one self-contained page
lunula --notebook notes.lun --serve 7878     # live at http://127.0.0.1:7878/, rebuilt when the file is saved
lunula --notebook notes/ --serve             # watch every .lun under notes/ and show the one saved last (port 7878)
```

## Writing one

- **Prose:** a top-level line starting with `;;` is markdown prose. The supported markdown is headings, paragraphs, `-`/`1.` lists, `*emphasis*`, `**strong**`, `` `code` ``, fenced code blocks, and `[links](https://…)`. Links with `javascript:` URLs are not made into links, and other HTML in prose is escaped. The first `# Heading` becomes the page title.
- **Hidden comments:** a single-`;` comment between forms is not shown. A comment at the end of a form's last line stays with its code.
- **Cells:** every top-level form is a cell. Cells run in order inside the `lunula` process with `eval`, in its single global environment, so a name a cell defines is visible to every cell after it. A cell that raises shows the error's message and kind; later cells still run.
- **Files:** cells run in the notebook's directory, so `(slurp "data.csv")` and `(import "lib.lun" :as m)` mean the files next to the notebook, wherever `lunula --notebook` is run from.
- **Directives:** put one of these on the line above a form.
  - `;; @hide-code` folds the code away under a "Code" toggle.
  - `;; @hide-result` hides the output.
- **Percent cells:** if any line between forms is `;; %%`, a cell is instead the whole run of forms between boundaries. A boundary is a `;; %%` line, prose, or a directive. Every form in the cell runs, and the cell shows the last value. Single-`;` comments inside the cell are kept as part of its code.

## What a cell shows

A cell shows what it printed first, then its value or its error.

- **Table:** a vector of maps that all have the same keys is shown as a table, with one row per map. Columns come in the order the first map's keys print in. Numbers are right-aligned.
- **HTML:** a string tagged `#html` is shown as HTML, for example `#html "<b>bold</b>"`. This inserts the markup as is, scripts included, so open only notebooks you trust. A notebook already runs whatever code it contains.
- **Anything else** is shown as printed Lunula.

## The page

- **Self-contained:** the page is a single file. The fonts come from Google Fonts; if they can't load, the page uses fallback fonts. The outputs baked into it were made when it was built.
- **Live in the browser:** if the WebAssembly build is found at build time, the page carries it. That is `web/lunula.js` in a checkout (`make web/lunula.js`), or `share/lunula/lunula.js` when installed. When the page opens, it runs every cell again, in order, in a worker. After that, editing a cell and pressing Run (or Ctrl+Enter) runs it against that session. A cell that runs longer than 8 s is stopped. The session then restarts with the cells that had already run. The browser cannot see your files, so the page carries the files the cells read while it was built (up to 8 MB in all) and writes them into the interpreter's memory first: a re-run cell can read those, but not a file no cell read at build time.
- **Static:** without the WebAssembly build the page is static, and its footer says so.
- **Live mode (`--serve`):** the server checks the file's modification time on each request and rebuilds the page when it changes. An open page checks `/version` and reloads itself. The server listens only on 127.0.0.1. Cells run in the server's own process, so names defined by earlier versions of the notebook persist, as in clerk.
