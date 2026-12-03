# Who holds a value

Each case says whether the marked update is **in place** or **copies**. These become tests.

| # | Program | Verdict |
|---|---|---|
| 1 | `(let [v [a b c]] (conj v 4))` (a b c are variables, so v is fresh and not a module constant) | in place |
| 2 | `(let [v [a b c] w (conj v 4)] [v w])` | copies |
| 3 | `(update m :k conj 1)` (m unique, its :k child held only by m) | in place, both levels |
| 4 | `(assoc m :k (conj (get m :k) 1))` (same m) | outer in place, inner copies |

## Rulings (2026-12-02)

General rule: a compiler **may remove** a hold and must **never add** one. So "copies" below
means "may copy"; "in place" is a promise. Cases 1-5 are tested in `tests/core.lun`.

| # | Program | Verdict |
|---|---|---|
| 5 | A user function receives its arguments owned. `(p v)` before a later use of v: the caller keeps a hold, so a write inside `p` copies; afterwards v is unique again. `(g v)` at v's last use: moved. | promise as stated |
| 6 | Fusing case 4 into case 3 | may |
| 7 | One resume of a uniquely held continuation, frame later conjs its vector | in place |
| 8 | Vector in handler state, `get`, conj, `put` | copies (keep it in a variable and `set!`) |
| 9 | Same, handler inlined | may be in place |
| 10 | `(update m :k f)` where f yields and k is resumed twice | first put-back copies; the last holder's is in place |
| 11 | `(recur (pop s) (peek s))`, `[(conj v 1) (count v)]` | in place: pure writers run after their siblings |
| 12 | A write to a shared value of n > 64 elements | amortised O(log n); sharing alone never triggers an O(n) copy |
| 13 | `(set! x (f x …))`, a place in `x`, or `&x` | in place: the value is moved out; if f raises, `x` keeps its old value |
| 14 | `try`, `handle` bodies using a local for the last time | in place; a local the `catch` also uses is held until then |
| 15 | `(owned v)` | v if its outer object has one holder, else raises `:shared`. Holds are fixed by these rules wherever `owned` can see them, so a compiler may not change its answer |

Consequence of 11: which of several failing arguments reports its error is unspecified. Effects stay in source order.
