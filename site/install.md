# Install

Lunula is built from source. There are no binary releases: the whole language is one C file, and building it takes about ten seconds.

You need:

- a C compiler: `zig`, `clang` or `gcc` (the installer uses the first of these it finds);
- `make`;
- to download it, `curl` or `wget`, and `tar`.

It is built and tested on x86-64 Linux. Nothing else is needed to run it: the binary depends only on libc, and the standard library is inside it.

## The one-line install

```sh
curl -fsSL https://alexalemi.com/lunula/install.sh | sh
```

This fetches the latest source that passed the tests from GitHub, builds it, checks that what it built runs, and installs it under `~/.local`:

| | |
|---|---|
| `~/.local/bin/lunula` | the program |
| `~/.local/share/lunula/` | what `lunula build` and `lunula notebook` need: the C source and headers, the notebook and formatting tools |
| `~/.local/share/nvim/site/` | syntax highlighting and editor support for Neovim |

If `~/.local/bin` is not on your `PATH`, the installer says so and prints the line to add. To install somewhere else:

```sh
curl -fsSL https://alexalemi.com/lunula/install.sh | sh -s -- --prefix /opt/lunula
```

[Read the script](install.sh) before you pipe it to a shell; it is sixty lines.

## From a checkout

```sh
git clone https://github.com/alexalemi/lunula
cd lunula
./install.sh                    # builds this checkout and installs it under ~/.local
./install.sh --prefix /opt/lunula
```

Or build it yourself. `make` uses `zig cc` unless you name another compiler:

```sh
make CC=gcc lunula              # or CC=clang; plain `make lunula` uses zig cc
./lunula                        # the REPL, straight from the checkout
make CC=gcc install             # ~/.local; PREFIX=/opt/lunula to change
```

`make uninstall` removes what `make install` put there.

## Check that it works

```console
$ lunula eval '(reduce + 0 (map inc (range 10)))'
$ lunula eval '(doc reduce)'
```

`lunula help` lists every subcommand, and `lunula` alone starts the REPL. [Scripts and the REPL](scripting.html) goes on from here.

## Keeping it up to date

```sh
lunula update            # install the latest, if it is newer than what you have
lunula update --check    # only say whether there is something newer
lunula update --force    # install the latest whatever is installed
```

`lunula update` runs the same installer. It leaves a copy you built yourself from newer or changed source alone, unless you pass `--force`.

## The compiler, later

`lunula` needs no compiler to run programs. Three features compile C while your program runs or builds, and for those the compiler must still be there: [`lunula build`](binaries.html), which makes an executable, and [`native` and `defc`](native.html), which compile one function or bind a C library. They use the compiler Lunula was built with; set `LN_CC` to use another.

## The browser build

The interpreter on these pages is the same C file compiled to WebAssembly with Emscripten:

```sh
make web/lunula.js       # needs emcc
```

`make install` builds it too when `emcc` is there, so that [notebooks](notebooks.html) can carry a REPL.

## License

Lunula is free software under the [MIT license](LICENSE).
