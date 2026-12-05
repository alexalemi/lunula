# Who holds a value

Each case says whether the marked update is **in place** or **copies**. These become tests.

| # | Program | Verdict |
|---|---|---|
| 1 | `(let [v [a b c]] (conj v 4))` (a b c are locals, so v is fresh and not a module constant) | in place |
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
| 8 | Vector in handler state, `get`, conj, `put` | copies (carry it as an argument of a function calling itself instead) |
| 9 | Same, handler inlined | may be in place |
| 10 | `(update m :k f)` where f yields and k is resumed twice | first put-back copies; the last holder's is in place |
| 11 | `(again (pop s) (peek s))` (a self call), `[(conj v 1) (count v)]` | in place: pure writers run after their siblings |
| 12 | A write to a shared value of n > 64 elements | amortised O(log n); sharing alone never triggers an O(n) copy |
| 13 | `(again (f x …))` (a self call) or `(let [x (f x …)] …)` at `x`'s last use | in place: the value is moved into `f` |
| 14 | `try`, `handle` bodies using a local for the last time | in place; a local the `catch` also uses is held until then |
| 15 | `(owned v)` | v if its outer object has one holder, else raises `:shared`. Holds are fixed by these rules wherever `owned` can see them, so a compiler may not change its answer |

Consequence of 11: which of several failing arguments reports its error is unspecified. Effects stay in source order.

## Rulings for refs and captures (Revision 7)

| # | Program | Verdict |
|---|---|---|
| 16 | `(swap! *st* conj x)`, `(swap! *st* assoc k v)` on a cell | the cell and the update both hold the value while it runs: a flat value (64 items or fewer) is copied once per update; a larger one is not copied flat (measured with `%copies`) |
| 17 | `(swap! *st* f)` with a function of yours | the same: `f` gets a value the state also holds |
| 18 | `@*st*` kept in a name, then `(swap! *st* assoc k v)` | the name keeps the old value; the update copies only what it changes |
| 19 | A fn made with captured `v`, then `v` used again outside | the fn holds v: writes on either side copy; a fn holds what it copied for as long as it lives. A fn literal that `let` binds and that is only ever called is not made (each call is its body), so it holds nothing |
| 20 | `(freeze v)` then `(thaw b)` | a new value; shared parts of `v` are shared in the result, so the first write to one of them copies |
