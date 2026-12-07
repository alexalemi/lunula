#!/bin/sh
# lunula update and install.sh against a GitHub that is two scripts (git, curl) and an archive of a stand-in for the source
cd "$(dirname "$0")/.."; set -u
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
fail() { echo "update: FAIL: $1"; exit 1; }
P="$T/a prefix"; mkdir -p "$T/bin" "$P/bin" "$P/share/lunula" "$T/src/lunula-x"
cp lunula "$P/bin/"; cp install.sh "$P/share/lunula/"
SHA=0123456789abcdef0123456789abcdef01234567
printf '#!/bin/sh\n[ -f "%s/down" ] && exit 1\n[ "$1" = ls-remote ] && [ "$3" = refs/heads/tested ] && printf "%s\\trefs/heads/tested\\n"\n' "$T" $SHA > "$T/bin/git"
printf '#!/bin/sh\nwhile [ $# -gt 0 ]; do [ "$1" = -o ] && o=$2; u=$1; shift; done\n[ -f "%s/down" ] && exit 22\ncase $u in https://github.com/alexalemi/lunula/archive/%s.tar.gz) cp "%s/a.tgz" "$o";; *) exit 22;; esac\n' "$T" $SHA "$T" > "$T/bin/curl"
chmod +x "$T/bin/git" "$T/bin/curl"
pack() { # ANSWER: an archive made at time 2000000000 whose lunula says ANSWER
  printf 'lunula:\n\tprintf "#!/bin/sh\\necho %s\\n" > lunula; chmod +x lunula\ninstall:\n\techo "$(VERSION_ID)" > "$(PREFIX)/share/lunula/VERSION"; touch "$(PREFIX)/installed"\n' "$1" > "$T/src/lunula-x/Makefile"
  : > "$T/src/lunula-x/lunula.c"; touch -d @2000000000 "$T/src/lunula-x"/*; tar -czf "$T/a.tgz" -C "$T/src" lunula-x; }
up() { o=$(PATH="$T/bin:$PATH" "$P/bin/lunula" update "$@" 2>&1); st=$?; }
is() { case $o in *"$2"*) ;; *) fail "$1: $o";; esac; [ $st = "$3" ] || fail "$1: status $st"; }
ran() { if [ -f "$P/installed" ]; then rm "$P/installed"; [ "$2" = yes ] || fail "$1: installed"; else [ "$2" = no ] || fail "$1: not installed"; fi; }
pack 55
echo "aaaa 1900000000" > "$P/share/lunula/VERSION"
up --check; is check "newer lunula (0123456)" 0; ran check no
pack 54; up; is "a build that does not work" "nothing was installed" 1; ran "a build that does not work" no
pack 55; up; is update "updated to 0123456" 0; ran update yes
[ "$(cat "$P/share/lunula/VERSION")" = "$SHA 2000000000" ] || fail "VERSION: $(cat "$P/share/lunula/VERSION")"
up; is "up to date" "up to date (0123456)" 0; ran "up to date" no
echo "$SHA 2000000000 local" > "$P/share/lunula/VERSION"; up; is "changed source" "newer or changed" 0; ran "changed source" no
echo "bbbb 2100000000" > "$P/share/lunula/VERSION"; up; is "a newer one" "newer or changed" 0; ran "a newer one" no
up --force; is force "updated to 0123456" 0; ran force yes
rm "$P/share/lunula/VERSION"; up; is "no VERSION" "updated to" 0; ran "no VERSION" yes
up --frob; is "a wrong option" "usage" 2
touch "$T/down"; up; is "no network" "could not reach" 1; ran "no network" no
o=$(./lunula update 2>&1); st=$?; is "in a checkout" "was not installed" 1
echo "update: ok"
