# Notebooks

A notebook is an ordinary `.lun` file. `lunula notebook` shows it as a page: lines that start with `;;` are prose, written in Markdown, and every top-level form is a cell with its output under it.

```lunula file=moons.lun
;; # The moons of Mars
;;
;; Two small moons, both found in 1877. Distances are from the planet's centre.

(def moons [{:name "Phobos" :km 9376 :days 0.319}
            {:name "Deimos" :km 23463 :days 1.263}])

;; A vector of maps with the same keys is shown as a table:

moons

;; Kepler's third law says that the square of the period over the cube of the distance
;; is the same for both. It nearly is:

(map (fn [m] (/ (* (m :days) (m :days)) (pow (/ (m :km) 1000.0) 3))) moons)

;; A test in a cell shows a verdict under it.

(test (count moons) 2)
```

```console
$ lunula notebook moons.lun -o moons.html
$- grep -v 'fonts.googleapis.com\|fonts.gstatic.com' moons.html > $ROOT/_site/notebook-example.html
```

[Here is the page that made](notebook-example.html). It is one self-contained file. (A notebook page asks Google Fonts for its typefaces and falls back to the system's; the copy here has those two links taken out, so that this site asks nothing of other servers.) Because the WebAssembly build was at hand when it was made, it carries the interpreter, and its **Open REPL** button gives you a prompt with the notebook's definitions in scope.

While you write, serve it instead. The page rebuilds each time you save the file, running [only the cells that need it](#what-runs-again):

```sh
lunula notebook moons.lun --serve          # http://127.0.0.1:7878/
lunula notebook notes/ --serve 8000        # every .lun under notes/; shows the one saved last
```

The notebook tool is itself a Lunula program, [`tools/notebook.lun`](tools/notebook.lun), of about 500 lines: it reads the forms, runs each one while keeping what it prints, and serves the page with the standard library's HTTP server.

@include docs/notebook.md
