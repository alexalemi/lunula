#!/bin/sh
# install.sh: build lunula and install it.
#
#   curl -fsSL https://alexalemi.com/lunula/install.sh | sh
#   ./install.sh [--prefix DIR]        from a checkout: builds that checkout
#   lunula update [--check|--force]    what is installed, brought up to date (this script, installed with it)
#
#   --prefix DIR   where to install (default ~/.local: DIR/bin, DIR/share)
#   --check        with update: only say whether there is something newer
#   --force        with update: install the latest even if what is installed is not older
#
# It downloads the branch `tested`: the last commit of main that passed the tests (.github/workflows/test.yml).
# Needs a C compiler (zig, clang or gcc) and make; to download, also tar, gzip and curl or wget.
set -eu
die() { echo "lunula: $*" >&2; exit 1; }
has() { command -v "$1" >/dev/null 2>&1; }
fetch() { # URL OUTFILE [HEADER]
  if has curl; then curl -fsSL ${3:+-H "$3"} -o "$2" "$1"
  elif has wget; then wget -q ${3:+--header="$3"} -O "$2" "$1"
  else die "curl or wget is needed to download"; fi; }
main() {
  repo=alexalemi/lunula prefix=${PREFIX:-$HOME/.local} update= check= force= src=
  while [ $# -gt 0 ]; do case $1 in
    --prefix) [ $# -gt 1 ] || die "--prefix needs a directory"; prefix=$2; shift;;
    --update) update=1;; --check) check=1;; --force) force=1;;
    *) echo "usage: lunula update [--check|--force], or install.sh [--prefix DIR]" >&2; exit 2;; esac; shift; done
  if [ -n "$check$force" ] && [ -z "$update" ]; then die "--check and --force go with lunula update"; fi
  here=; [ -z "$update" ] && [ -f "$0" ] && here=$(cd "$(dirname "$0")" && pwd)
  id=
  if [ -n "$here" ] && [ -f "$here/lunula.c" ] && [ -f "$here/Makefile" ]; then src=$here
  else
    tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT; trap 'exit 1' INT TERM
    sha=; if has git; then sha=$(GIT_TERMINAL_PROMPT=0 git ls-remote "https://github.com/$repo.git" refs/heads/tested 2>/dev/null | cut -f1) || sha=; fi
    if [ -z "$sha" ]; then fetch "https://api.github.com/repos/$repo/commits/tested" "$tmp/sha" "Accept: application/vnd.github.sha" 2>/dev/null && sha=$(cat "$tmp/sha") || sha=; fi
    case $sha in ''|*[!0-9a-f]*) die "could not reach https://github.com/$repo";; esac
    short=$(echo "$sha" | cut -c1-7)
    # VERSION: the commit installed, when it was made, and "local" if it was built from files changed since
    had= hadt=0 local=; if [ -n "$update" ] && [ -f "$prefix/share/lunula/VERSION" ]; then read -r had hadt local < "$prefix/share/lunula/VERSION" || true; fi
    if [ "$had" = "$sha" ] && [ -z "$local$force" ]; then echo "lunula is up to date ($short)"; return; fi
    fetch "https://github.com/$repo/archive/$sha.tar.gz" "$tmp/l.tgz" || die "download failed"
    mkdir "$tmp/x"; tar -xzf "$tmp/l.tgz" -C "$tmp/x" || die "the download is damaged"
    src=$(echo "$tmp"/x/*); [ -f "$src/lunula.c" ] || die "the download is not lunula"
    t=$(stat -c %Y "$src/Makefile" 2>/dev/null || stat -f %m "$src/Makefile") # an archive's files have the commit's time
    if [ -n "$update" ] && [ -z "$force" ] && [ "${hadt:-0}" -ge "$t" ]; then
      echo "what is installed was built from newer or changed source; the latest published is $short (lunula update --force installs that)"; return; fi
    if [ -n "$check" ]; then echo "there is a newer lunula ($short): lunula update installs it"; return; fi
    id="$sha $t"
  fi
  cc=; for c in zig clang gcc cc; do if has $c; then cc=$c; break; fi; done
  [ -n "$cc" ] || die "a C compiler is needed: zig, clang or gcc"
  has make || die "make is needed"
  [ $cc = zig ] && cc="zig cc"
  echo "building lunula with $cc ..."
  cd "$src"
  make CC="$cc" lunula >build.log 2>&1 || { tail -20 build.log >&2; die "the build failed; nothing was installed"; }
  [ "$(./lunula -e '(reduce + 0 (map inc (range 10)))' 2>&1)" = 55 ] || die "what was built does not run; nothing was installed"
  make CC="$cc" PREFIX="$prefix" ${id:+"VERSION_ID=$id"} install >build.log 2>&1 || { tail -5 build.log >&2; die "could not install in $prefix (--prefix DIR installs elsewhere)"; }
  rm -f build.log
  if [ -n "$update" ]; then echo "lunula is updated to $short"; return; fi
  echo "installed $prefix/bin/lunula"
  case ":$PATH:" in *":$prefix/bin:"*) ;; *) echo "add it to your PATH: export PATH=\"$prefix/bin:\$PATH\"";; esac
}
main "$@"; exit
