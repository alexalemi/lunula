# Lunula notebooks

A notebook is an ordinary `.lun` file. `tools/notebook.py` shows it as a page of prose and live cells, in the same look as the tour (`docs/tutorial.html`, whose chapter 16 introduces notebooks alongside the other tools). It needs only Python 3 and node, and it uses the WebAssembly build (`web/lunula.js`, made by `make web/lunula.js`).

```
python3 tools/notebook.py notes.lun -o notes.html    # one self-contained page
python3 tools/notebook.py notes.lun --serve 7878     # live: http://127.0.0.1:7878/
python3 tools/notebook.py notes/ --serve 7878        # watch every .lun under notes/, show the one saved last
```

## Writing one

- **Prose:** a top-level line starting with `;;` is markdown prose. The supported markdown is headings, paragraphs, `-`/`1.` lists, `*emphasis*`, `**strong**`, `` `code` ``, fenced code blocks, and `[links](https://…)`. The first `# Heading` becomes the page title.
- **Hidden comments:** a single-`;` comment between forms is not shown.
- **Cells:** every top-level form is a cell. Cells run in order in one session, so a name defined in one cell is visible to every cell after it. If a cell raises an error, the error is shown in that cell and the following cells still run.
- **Directives:** put one of these on the line above a form.
  - `;; @hide-code` folds the cell's code away. A "Code" toggle reveals it, and you can still edit it there.
  - `;; @hide-result` hides the cell's output.
- **Percent cells:** if any top-level line is `;; %%` (anything after the `%%` is ignored), a cell is instead the whole run of code between boundaries. A boundary is a `;; %%` line, prose, or a directive. Every form in the cell runs, but only the last form's value is shown. Single-`;` comments inside such a cell are kept.

## What a cell shows

A cell shows what it printed first, then its value or the error it raised.

- **Table:** a vector of maps that all have the same keys is shown as a table, with one row per map. Columns come in the order the first map prints in. Numbers are right-aligned.
- **HTML:** a string tagged `#html` is shown as HTML, for example `#html "<b>bold</b>"`. This inserts the markup as is, scripts included, so open only notebooks you trust. A notebook can already run any code it likes in the page.
- **Anything else** is shown as printed Lunula.

## The page

- **Offline:** the page is one file with the interpreter inlined, and it works without a network connection. The fonts come from Google Fonts; if they can't load, the page uses fallback fonts.
- **Baked outputs:** the outputs in the file were made when the page was built, so they show even without JavaScript.
- **Re-running:** when the page loads, it runs every cell again, in order, in a worker. After that, editing a cell and pressing Run (or Ctrl+Enter) runs it against that session, as in Jupyter. A cell that runs longer than 8 s is stopped. The session then restarts with the cells that had run successfully.
- **Live mode:** with `--serve`, the server rebuilds the page whenever the file is saved. An open page checks `/version` and reloads itself. The server listens only on 127.0.0.1.

Code shared with the tour (running cells in the WebAssembly build, the engine, the stylesheet) lives in `docs/cells.py`.
