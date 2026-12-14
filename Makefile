.DEFAULT_GOAL := lunula
CC = zig cc
CFLAGS = -std=gnu11 -O2 -fno-sanitize=all -fomit-frame-pointer -falign-functions=64 -Wall -Wextra -Wno-misleading-indentation
STD = $(wildcard lib/std/*.lun)
# lunula.c: the one file that ships, made from src/ by joining its pieces in name order; committed with them (a download
# of the repository and lunula update find it), never edited: tests/run.sh checks that it is the pieces joined.
SRC = $(sort $(wildcard src/*.c))
lunula.c: $(SRC)
	cat $(SRC) > $@.tmp && chmod a-w $@.tmp && mv -f $@.tmp $@
std.h: tools/stdgen.c $(STD)
	$(CC) -O1 -o stdgen tools/stdgen.c && ./stdgen $(STD) > $@.tmp && mv $@.tmp $@ && rm -f stdgen
# prelude.h: the prelude's functions compiled and the index of its text (the image, see lunula.c), written by a first build of lunula that has neither.
# Only a build given -DLN_IMG includes it: lunula.c builds as before without (the embedding API, lunula build, the browser).
prelude.h: lunula.c lunula.h lunula_rt.h std.h
	$(CC) -std=gnu11 -O0 -fno-sanitize=all -w -o lunula0 lunula.c -lm && ./lunula0 %image > $@.tmp && mv $@.tmp $@ && rm -f lunula0
UNAME_S := $(shell uname -s)
STRIP := $(if $(filter Darwin,$(UNAME_S)),,-s)
lunula: lunula.c lunula.h lunula_rt.h std.h prelude.h
	$(CC) $(CFLAGS) -DLN_IMG -DLN_CCDEF='"$(CC)"' $(STRIP) -o $@ lunula.c -lm
lunula-asan: lunula.c lunula.h lunula_rt.h std.h prelude.h
	clang -std=gnu11 -DLN_VERIFY -DLN_IMG -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined -DLN_SWITCH -o $@ lunula.c -lm
embed-test: lunula.c lunula.h tests/embed.c std.h
	clang -std=gnu11 -DLN_VERIFY -DLN_LIB -DLN_SWITCH -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/embed.c lunula.c -lm
# several VMs in one process (tests/vms.c): checked, as the interpreter itself is built, and with one VM a thread under TSan
vms-test: lunula.c lunula.h lunula_rt.h tests/vms.c std.h prelude.h
	clang -std=gnu11 -DLN_VERIFY -DLN_IMG -DLN_LIB -DLN_SWITCH -DVMS_NATIVE -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o $@ tests/vms.c lunula.c -lm -lpthread
vms-fast: lunula.c lunula.h lunula_rt.h tests/vms.c std.h prelude.h
	$(CC) $(CFLAGS) -DLN_IMG -DLN_LIB -DVMS_NATIVE -DLN_CCDEF='"$(CC)"' -o $@ tests/vms.c lunula.c -lm -lpthread
vms-tsan: lunula.c lunula.h lunula_rt.h tests/vms.c std.h
	clang -std=gnu11 -DLN_LIB -g -O1 -fsanitize=thread -o $@ tests/vms.c lunula.c -lm -lpthread
test: lunula lunula-asan lunula-aot.o embed-test vms-test vms-fast vms-tsan
	./tests/run.sh
.PHONY: test

# Real programs timed against a base commit (bench/track.sh: BASE=commit, default HEAD~1 or HEAD when the sources
# have changes); the rows are appended to bench/history.tsv.
bench:
	nice -n 5 bench/track.sh $(BASE)
.PHONY: bench
lunula-aot.o: lunula.c lunula.h lunula_rt.h std.h
	clang -std=gnu11 -DLN_VERIFY -DLN_AOT -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined -DLN_SWITCH -c -o $@ lunula.c
web/lunula.js: web/repl.c lunula.c lunula.h lunula_rt.h std.h
	emcc -O2 -std=gnu11 -w -D_GNU_SOURCE -sMODULARIZE -sEXPORT_NAME=Lunula -sSINGLE_FILE -sALLOW_MEMORY_GROWTH -sINITIAL_MEMORY=67108864 -sTOTAL_STACK=4194304 -sEXPORTED_RUNTIME_METHODS=cwrap -sENVIRONMENT=web,worker,node -o $@ web/repl.c
docs/cheatsheet.pdf: docs/cheatsheet.typ
	typst compile --font-path docs/fonts docs/cheatsheet.typ $@
docs/tutorial.html: docs/tutorial.src.html docs/build.py web/lunula.js lunula
	python3 docs/build.py
# make install [PREFIX=~/.local]: the binary in bin/, the sources `lunula build` builds against in share/lunula/,
# and the Neovim files in share/nvim/site/ (on Neovim's runtime path by default when PREFIX is ~/.local)
PREFIX ?= $(HOME)/.local
# what share/lunula/VERSION says, for lunula update: commit, its time, "local" when files differ from it
VERSION_ID ?= $(shell git log -1 --format='%H %ct' 2>/dev/null)$(shell git diff --quiet HEAD 2>/dev/null || echo ' local')
install: lunula
	if command -v emcc >/dev/null 2>&1; then $(MAKE) web/lunula.js; fi   # the notebook's browser engine, kept in step
	install -d $(PREFIX)/bin $(PREFIX)/share/lunula
	install -m 755 lunula $(PREFIX)/bin/lunula
	install -m 644 lunula.c lunula.h lunula_rt.h std.h tools/notebook.lun tools/fmt.lun tools/notebook-page.html $(PREFIX)/share/lunula/
	install -m 755 install.sh $(PREFIX)/share/lunula/   # lunula update runs it
	echo '$(VERSION_ID)' > $(PREFIX)/share/lunula/VERSION
	if [ -f web/lunula.js ]; then install -m 644 web/lunula.js $(PREFIX)/share/lunula/lunula.js; fi
	for f in $$(cd editors/nvim && find . -type f); do install -D -m 644 editors/nvim/$$f $(PREFIX)/share/nvim/site/$$f; done
	install -d $(PREFIX)/share/nvim/site/parser   # the tree-sitter parser, from the generated C in editors/tree-sitter-lunula
	$(CC) -shared -fPIC -O2 -w -Ieditors/tree-sitter-lunula/src -o $(PREFIX)/share/nvim/site/parser/lunula.so.tmp editors/tree-sitter-lunula/src/parser.c \
	  && mv $(PREFIX)/share/nvim/site/parser/lunula.so.tmp $(PREFIX)/share/nvim/site/parser/lunula.so || echo "the tree-sitter parser did not build; Neovim falls back to regex syntax"
uninstall:
	rm -f $(PREFIX)/bin/lunula
	rm -rf $(PREFIX)/share/lunula
	cd editors/nvim && for f in $$(find . -type f); do rm -f $(PREFIX)/share/nvim/site/$$f; done
	rm -f $(PREFIX)/share/nvim/site/parser/lunula.so
.PHONY: install uninstall

# The website, into _site/ (site/build.lun says how to look at it). Needs emcc and node as well as a C compiler.
site: lunula web/lunula.js
	./lunula site/build.lun
.PHONY: site
