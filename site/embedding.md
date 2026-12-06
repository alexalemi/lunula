# Embedding in C

Lunula is one C file, `lunula.c`, with a header, [`lunula.h`](lunula.h). To put it in a C or C++ program, compile `lunula.c` with `-DLN_LIB` (which leaves out its `main`) and link it in. There is no library to install and nothing to configure.

A script can do nothing to the outside world except through names the host gives it, and your program is the host. A script you embed cannot open a file, start a process or print unless you let it, and you can add questions of your own.

## A host

This program gives its scripts a `*price*` question, takes over their output, runs a script, and then calls a function the script defined.

```c file=host.c
#include "lunula.h"
#include <stdio.h>
#include <string.h>

/* (*println* ...) and (*print* ...) end up here: the host decides where output goes */
static ln_value on_write(LnVM *vm, void *data, const ln_value *args, int n) {
  (void)n;
  printf("[script] %s", ln_as_string(vm, args[0], NULL));
  *(int *)data += 1;
  return LN_NIL_VALUE;
}

/* a question of our own: (*price* "tea") */
static ln_value on_price(LnVM *vm, void *data, const ln_value *args, int n) {
  (void)data; (void)n;
  const char *item = ln_as_string(vm, args[0], NULL);
  if (!item) ln_raise(vm, ln_string(vm, "price: not a name", 17));
  return ln_int(vm, strcmp(item, "tea") == 0 ? 3 : 5);
}

int main(void) {
  int writes = 0;
  LnVM *vm = ln_open();
  ln_defop(vm, "write", 1, on_write, &writes);
  ln_defop(vm, "price", 1, on_price, NULL);

  const char *script =
    "(defn bill [items] (reduce + 0 (map (fn [i] (*price* i)) items)))"
    "(*println* \"tea and cake:\" (bill [\"tea\" \"cake\"]))";
  if (ln_eval(vm, script, strlen(script), NULL)) {
    fprintf(stderr, "%s\n", ln_error_text(vm));
    return 1;
  }

  /* call a function the script defined, with a value built in C */
  ln_value order = ln_vector(vm, (ln_value[]){ln_string(vm, "tea", 3), ln_string(vm, "tea", 3)}, 2);
  ln_value total;
  if (ln_call_global(vm, "bill", &order, 1, &total) == 0)
    printf("two teas: %lld\n", (long long)ln_as_int(vm, total));
  ln_unref(vm, total);

  /* an error in the script comes back as a status and a message */
  const char *bad = "(bill [42])";
  if (ln_eval(vm, bad, strlen(bad), NULL))
    printf("the script failed: %s\n", ln_error_text(vm));

  printf("the script wrote %d times\n", writes);
  ln_close(vm);
  return 0;
}
```

Put `lunula.c`, `lunula.h`, `lunula_rt.h` and `std.h` next to it (`std.h` is made by `make`; an installed Lunula has all four in `~/.local/share/lunula`), and compile the two files together:

```sh
cc -O2 -DLN_LIB -o host host.c lunula.c -lm
```

```console
$- cp $ROOT/lunula.c $ROOT/lunula.h $ROOT/lunula_rt.h $ROOT/std.h .
$- cc -O1 -w -DLN_LIB -o host host.c lunula.c -lm
$ ./host
```

## The shape of the API

Every function takes the interpreter, an `LnVM*`. The whole API is about thirty functions; [`lunula.h`](lunula.h) is the reference, and it is short.

| | |
|---|---|
| `ln_open()`, `ln_close(vm)` | make an interpreter; free it and every value of it |
| `ln_eval(vm, src, len, &out)` | run source text: 0, or 1 on an error |
| `ln_global(vm, "name")`, `ln_call(vm, f, args, n, &out)` | look up a global; call a function value |
| `ln_call_global(vm, "main", args, n, &out)` | call a global by name, giving it the host names it uses |
| `ln_defop(vm, "name", params, fn, data)` | answer a question: scripts see it as `*name*` |
| `ln_raise(vm, value)` | inside a host function: raise an error in the script |
| `ln_error_text(vm)`, `ln_error(vm)` | the last error, as text and as a value |
| `ln_int`, `ln_float`, `ln_bool`, `ln_string`, `ln_keyword`, `ln_vector`, `ln_map` | make values |
| `ln_typeof`, `ln_as_int`, `ln_as_float`, `ln_as_string`, `ln_truthy`, `ln_count`, `ln_nth`, `ln_get` | read them |
| `ln_push(vm, vec, x)`, `ln_set(vm, map, key, x)` | a vector or map with one more item |
| `ln_print(vm, v)` | a value as text you `free()` |
| `ln_ref`, `ln_unref` | keep a value, and let it go |

**Ownership** is by reference count. A function that returns an `ln_value` gives you a reference, and you `ln_unref` it when you are done. `ln_vector`, `ln_push`, `ln_set`, `ln_raise` and `ln_call` take over the references you pass them. Everything else borrows. `ln_live(vm)` counts live objects, which makes a leak check one line in a test.

**The host's names.** `ln_defop(vm, "price", ...)` is what makes `(*price* "tea")` work in a script. Some names are the interpreter's own and you may replace them: `"write"` and `"write-err"` are under `*print*`, `*println*` and `*eprintln*`; `"read-file"`, `"write-file"` and `"append-file"` are under `*slurp*` and `*spit*`; `"random"` and `"args"` are under `*rand*` and `*args*`. Replace `"read-file"` with a function that only reads from one directory, and that is all a script can read.

**Errors.** `ln_eval` and `ln_call` return 1 when the script raised and nothing caught it; `ln_error_text` has the message a person would read, and `ln_error` the value that was raised. A host function raises into the script with `ln_raise`, and the script can `catch` it like any other error.

**Several interpreters.** A process can open as many as it likes, each with its own definitions and memory. One thread at a time uses an interpreter; different interpreters can run on different threads at once. A value belongs to the interpreter that made it: pass numbers and text between two yourself.

**Pausing.** A script can stop at a question and hand the host the rest of itself, as it can to any caller (the [tutorial](tutorial.html#runs) has the idea). `ln_call` on that value carries on. That is how a host drives a script one step at a time, such as a game's behaviour script or a job that waits for I/O, without threads. The one limit: a script cannot pause across a host function that is still running.

## The same engine in a browser

The interpreter in these pages is `lunula.c` compiled by Emscripten with a five-line wrapper, [`web/repl.c`](web/repl.c): one function, source text in, printed value out. `make web/lunula.js` builds it.

## Worked examples in the repository

[`tests/embed.c`](tests/embed.c) exercises the whole API, including errors in both directions and pausing. [`tests/vms.c`](tests/vms.c) runs several interpreters in one process and on several threads.
