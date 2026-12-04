# SICM in Lunula: coverage, verification, timings, warts

*Structure and Interpretation of Classical Mechanics* (Sussman & Wisdom, 2nd ed.), worked through in Lunula with the
frozen r3 binary. The code is in `experiments/sicm/`:

| File | Lines | What |
|---|---|---|
| `mech.lun` | ~990 | the library: rationals, canonical symbolic expressions and simplifier, up/down structures, matrices, differentials, `D`/`partial`/operators, literal functions, generic arithmetic, Lagrangian and Hamiltonian machinery, rigid-body rotations, canonical transformations, Lie series, expression-to-code compiler, the `define`/`sicm` notation macros |
| `num.lun` | ~190 | float numerics: adaptive Gauss-Kronrod quadrature, Brent, Nelder-Mead, bisection, Gaussian elimination, Dormand-Prince 5(4), surfaces of section (Hénon's trick) |
| `plot.lun` | ~45 | SVG line and point plots; `plot/save` writes to `$SICM_OUT` only when it is set |
| `basics.lun` | ~90 | 55 tests of the foundations: rationals, canonical form, structures, nested `D` and perturbation confusion, literal functions, operators, the macros |
| `ch1.lun` ... `ch7.lun` | 100-290 each | the chapters |

Run any file with `lunula --test FILE` (or plain `lunula FILE`, which stops at the first failing test). Every file
passes: basics 55, ch1 47, ch2 15, ch3 28, ch4 12, ch5 20, ch6 12, ch7 10 tests (199).

**Caveat on numbering.** The book was not consulted during the run (no network, as instructed). Section titles,
exercise numbers and the book's printed results below are from memory and marked as recalled; every result was
checked independently (sympy, scipy, or an identity), so a wrong recollection affects only the labels.

**Update (2026-12-04): generic functions.** Lunula now has `defmethod` (PLAN Revision 19), and `mech.lun` gives the
built-in `+ - * / atan sin cos tan exp log sqrt asin acos sinh cosh pow` methods for its kinds, symbols and functions
(all `derive`d below `:sicm`), so `(+ 'a 1)`, `(* 2 (up 1 2))` and `(sin 'x)` work outside the macros. The macros
still rename two names: `/` (the book's `/` of two integers is exact, Lunula's is a float, and no library may change
what numbers do) and `abs` (made from `<`, which does not order expressions); they also still give the library's
names without the prefix. Warts 1 and 2 below are answered; wart 3 has `std/ratio`, but no `1/2` literal. All 199
tests and 66 sympy checks pass; the chapters' times are unchanged (ch3 14.6 s, ch1 2.2 s).

## Coverage

Legend: **done** = the book's worked example (or my reconstruction of it) runs and is checked; **partial** = part of
it; **skipped** = not attempted, with the reason. Check provenance: *book* = a number I remember the book printing,
*sympy* = the symbolic result compared with an independent sympy computation (`simplify(a-b) == 0`), *scipy* = compared
with scipy/numpy, *identity* = a mathematical identity checked inside Lunula (e.g. a result minus another way of getting
it simplifies to 0).

### Chapter 1, Lagrangian mechanics (`ch1.lun`, 47 tests, 35 sympy checks)

| Section (recalled) | Status | Checks |
|---|---|---|
| 1.1-1.3 configuration space, generalized coordinates, stationary action | skipped: no computation in them | |
| 1.4 computing actions: free-particle action, varied paths, minimizing over eps | done | book (435, 436.29121428571153), scipy quad + minimize_scalar |
| 1.4 `find-path` for the harmonic oscillator (Lagrange-interpolated path, Nelder-Mead) + error plot | done | error vs cos t < 2e-4 |
| 1.5 Lagrange equations: free particle (test path, literal path), harmonic oscillator proposed solution, uniform acceleration, central potential with literal `U` | done | sympy |
| 1.6 coordinate transformations (`F->C` polar), central potential in polar coordinates, rotating coordinates, the driven pendulum (directly and by `F->C` from the uniform field) | done | sympy, identity |
| 1.7 evolution: `Lagrangian->state-derivative`, `state-advancer` (book's 10-second run), the periodically driven pendulum (3 plots) | done | book (3.71279166 ...), scipy; pendulum at t=20, 40 vs scipy (chaotic later: see below) |
| 1.8 conserved quantities: energy (symbolic and drift along a numerical orbit), Noether's theorem for rotations | done | sympy |
| 1.9 abstraction of path functions: `Gamma-bar`, `Dt`, `Euler-Lagrange-operator` | done | sympy |
| 1.10 constrained motion: coordinate constraints with a Lagrange multiplier (the pendulum) | partial: derivative (nonholonomic) constraints not reached (plan budget) | sympy |
| Exercises: 1.5 (solution process), 1.9 (a) pendulum (b) Hénon-Heiles (c) sphere, 1.10 (acceleration-dependent Lagrangian, general-order Lagrange equations), bead on a helix, bead on a rotating hoop, 1.20 sliding pendulum, the double pendulum (rectangular -> angles by `F->C`) | done | sympy |
| 1.6.4 total time derivatives: adding Dt F(t, q) leaves the Lagrange equations unchanged; Galilean boost of the free particle = L + Dt(m u x + m u² t/2) | done | identity |
| central force in spherical coordinates (exercise, recalled) | done | sympy |
| restricted three-body problem in the rotating frame (exercise, recalled): equations, an orbit (μ = 0.1), Jacobi constant conserved to 7e-12 over t=50 | done | L by construction (my own); equations sympy; plot |
| Other exercises (Fermat optics, δ-operator properties, Kepler's third law, two-bar linkage, dumbbell, Foucault ...) | not reached (stopped for plan budget: 7-day usage at 65%) | |

### Chapter 2, rigid bodies (`ch2.lun`, 15 tests, 5 sympy checks)

| Section (recalled) | Status | Checks |
|---|---|---|
| 2.1-2.5 kinetic energy, inertia tensor, principal moments | done (point masses, Jacobi eigenvalues) | closed form |
| 2.6-2.7 angular velocity from `M` (`M-of-q->omega-of-t`, `M->omega-body`), Euler angles | done | sympy; identity (`M`-derived ω equals the closed form) |
| 2.8 vector angular momentum, `L_z` = `p_phi` | done | sympy, identity |
| 2.9 motion of the free rigid body: the book's run (A=1, B=√2, C=2, to t=100) with energy and L errors plotted | done | scipy (state at t=100 to 8 digits); errors < 1e-11 |
| 2.10 Euler's equations | done (dL_body/dt = L_body × ω_body at a state, through the Lagrange equations) | identity, 1e-15 |
| 2.11 the axisymmetric top (Lagrange equations, A=B reduction, numerical nutation plot) | done | sympy, identity |
| spin-orbit coupling: strobed section of a Hyperion-like moon (e=0.1) | done (my own formulation of the equation of motion) | area preservation (det = 1 to 1.4e-7) |
| nonsingular coordinates / quaternions | not reached (stopped for plan budget: 7-day usage at 65%) | |
| exercises | not reached (stopped for plan budget: 7-day usage at 65%) | |

### Chapter 3, Hamiltonian mechanics (`ch3.lun`, 28 tests, 11 sympy checks)

| Section (recalled) | Status | Checks |
|---|---|---|
| 3.1 Hamilton's equations, Legendre transformation: rectangular with literal `V(x, y)`, central polar, axisymmetric top (non-diagonal mass matrix), driven pendulum, double pendulum; `Hamiltonian->Lagrangian` round trip | done | sympy, identity |
| 3.2 Poisson brackets: `{F,G}` of literal functions, antisymmetry, Jacobi identity, Leibniz, `{x,p}`, angular momentum algebra, `{L, H}` = 0 | done | sympy, identity |
| 3.3 one degree of freedom: pendulum phase portrait | done (plot) | |
| 3.4 phase space reduction: `∂H/∂φ` = 0 for the central potential, the top's conserved momenta along a numerical orbit | done | sympy; drift < 3e-10 |
| 3.5 phase space evolution, 3.8 Liouville's theorem: Jacobian determinant of the driven pendulum's flow; a damped pendulum shrinks area as e^{-αt} | done | identity |
| 3.6 surfaces of section: driven pendulum (stroboscopic, A=0.05, ω=4.2ω0), Hénon-Heiles at E=1/12 and 1/8 | done (plots) | scipy: crossing times and points to 1e-7 |
| 3.7 exponential divergence: largest Lyapunov exponent (Benettin renormalization, d0 = 1e-8, t = 1500) for a regular and a chaotic Hénon-Heiles orbit at E = 1/8 | done (0.0040 vs 0.038) | scipy: regular 0.0040373 (same to 5 digits); chaotic 0.0359 (finite-time estimate of a chaotic orbit; same order, as expected) |
| standard map | in `ch4.lun` | |

### Chapter 4, phase space structure (`ch4.lun`, 12 tests)

| Section (recalled) | Status | Checks |
|---|---|---|
| 4.1 emergence of the divided phase space: Hénon-Heiles at E=1/6 | done (plot) | |
| 4.2 linear stability: the pendulum's linearization (symbolic `D` of the state derivative), eigenvalues; fixed points of maps: Kapitza's inverted pendulum (trace of the period map vs drive frequency) | done | closed form; scipy (traces to 1e-5) |
| standard map (orbits plot, area preservation, fixed point types) | done | |
| 4.3 homoclinic tangle: stable and unstable manifolds of the standard map's hyperbolic point | done (plot) | eigenvector check |
| 4.4 integrable systems | not reached (stopped for plan budget: 7-day usage at 65%) | |
| 4.5 Poincaré-Birkhoff: period-2 and period-5 orbit pairs by Newton's method, Greene's residues (one elliptic, one hyperbolic) | done | numpy fsolve: same orbits, residues to 1e-15 |
| 4.6 invariant curves: rotation numbers | partial (rotation numbers; no search for a particular invariant curve) | |

### Chapter 5, canonical transformations (`ch5.lun`, 20 tests, 8 sympy checks)

| Section (recalled) | Status | Checks |
|---|---|---|
| 5.1 point transformations: `F->CT` polar, `H` in polar coordinates, `canonical?` | done | sympy, identity |
| 5.2 general canonical transformations: `polar-canonical`, the oscillator as ω I, symplectic test (MᵀJM = J) on canonical and non-canonical maps, the rotating frame (time-dependent) | done | sympy, identity |
| 5.3 invariants: Poisson brackets of new coordinates computed in old ones | done | identity |
| 5.4 generating functions: F1 for `polar-canonical`, F2 for point transformations | done (checked as consistency of the derivatives, not by solving the implicit equations in general) | sympy, identity |
| 5.5 extended phase space | done (state derivative) | sympy |
| reduced phase space, integral invariants | not reached (stopped for plan budget: 7-day usage at 65%) | |

### Chapter 6, canonical evolution (`ch6.lun`, 12 tests, 3 sympy checks)

| Section (recalled) | Status | Checks |
|---|---|---|
| 6.1 Hamilton-Jacobi: the oscillator's action S(t, x, x0) solves HJ; p0 = -∂S/∂x0; Kepler separation in polar coordinates | done | identity, sympy |
| 6.2 time evolution is canonical: the oscillator's exact flow (symbolic), Hénon-Heiles flow (numerical 4x4 Jacobian) | done | identity |
| 6.3-6.4 Lie transforms, Lie series: the oscillator to dt^6 (equals the Taylor series of the exact solution), the pendulum to dt^4 (vs the integrator at dt=0.05) | done | sympy, identity, numerical |
| 6.5 exponential identities: e^{εL}{F,G} = {e^{εL}F, e^{εL}G} and e^{εL}(FG) = (e^{εL}F)(e^{εL}G) to order 3 | done | identity |

### Chapter 7, canonical perturbation theory (`ch7.lun`, 10 tests, 4 sympy checks)

| Section (recalled) | Status | Checks |
|---|---|---|
| 7.1-7.2 the pendulum as a perturbed rotor: first-order generator, H' to second order (p²/2α + ε²αβ²/4p²), rotation frequency vs exact quadrature and vs the integrator | done | sympy; scipy quad (frequencies to 1e-15); error falls as ε⁴ |
| 7.3-7.4 resonances: two-resonance driven rotor, sections below and above Chirikov overlap, island half-width vs the pendulum approximation | done (plots, width 0.25 vs predicted 0.283) | |
| secular terms, many degrees of freedom | not reached (stopped for plan budget: 7-day usage at 65%) | |

## How results were verified

- Symbolic results: each chapter's `(sym "label" expr)` appends `label<TAB>sympy-text` to `$SICM_PY` when set
  (`m/->py` prints an expression as sympy input). A checker per chapter (`/tmp/claude-1000/-home-alemi-projects/756f643e-a477-41bd-8732-33c2e018b600/scratchpad/sicm/verify_chN.py`, with
  `vcommon.py` beside it, run with `python3 -I`; the scratch dir is not durable, and `/tmp/claude-1000/-home-alemi-projects/756f643e-a477-41bd-8732-33c2e018b600/scratchpad/sicm/regress.sh` reruns
  every test and checker) computes the same thing from scratch in sympy (its own Lagrange equations, Legendre transforms by
  `solve`, Poisson brackets, Lie series) and compares with `simplify(a - b) == 0`. 66 results, all equal. A negative
  control (two planted errors) was caught.
- Expected values in the `.lun` files were filled in with `lunula --test --accept` and only kept after the sympy
  check passed (and see wart 4).
- Numbers: scipy `solve_ivp` (DOP853, rtol 1e-12/1e-13), `quad`, `minimize_scalar`, `fsolve` on the same problems.
- Plots were rendered with `rsvg-convert` and looked at: the driven pendulum (θ wraps after t≈60), Hénon-Heiles at
  1/8 (islands in a chaotic sea), the driven pendulum's section and the spin-orbit section match the book's figures as
  I remember them.
- The driven pendulum of 1.7 is chaotic: θ(100) is 95.7, 74.1, 175.5 for scipy at rtol 1e-9, 1e-11, 1e-13. Lunula
  gives 88.7. Only t ≤ 40 is compared (to 1e-6).
- basics and ch1-ch7 give the same printed output under plain and `-O`, except the last digits of three floats in
  ch2; under `-c` the same as plain (ch1-ch7 before the ch1/ch3 additions, basics after).

## Timings

AMD Ryzen 7 6800H; wall time of whole runs, `lunula` frozen r3.

| | plain | `-O` | `-c` build | `-c` run |
|---|---|---|---|---|
| basics | 0.03 s | 0.03 s | 48 s | same |
| ch1 | 2.1 s (2.3 s now) | 2.0 s (2.2 s now) | 66 s | 2.1 s |
| ch2 | 2.0 s | 2.1 s | 69 s | 2.1 s |
| ch3 | 11.5 s (14.4 s now) | 12.4 s (16.0 s now) | 68 s | 12.0 s |
| ch4 | 4.2 s | 4.6 s | 71 s | 4.4 s |
| ch5 | 0.04 s | 0.04 s | 61 s | 0.05 s |
| ch6 | 0.06 s | 0.06 s | 62 s | 0.07 s |
| ch7 | 3.7 s | 4.0 s | 64 s | 4.0 s |

(`-c` columns measured before the ch1 additions (restricted three-body) and ch3's Lyapunov exponents; "now" is after.)

Heavy parts, alone:

| Part | Lunula | Reference |
|---|---|---|
| `find-path`, harmonic oscillator, 3 interior points (169 Nelder-Mead steps, each an adaptive quadrature of L∘Γ[q] with forward-mode D) | 1.07 s | |
| Hénon-Heiles section, 200 crossings, E=1/8, rtol 1e-10: state derivative through the generic arithmetic | 169 ms/crossing (64× slower) | |
| same, derivative compiled from the symbolic expression by `eval` | 2.64 ms/crossing (527 ms) | scipy RK45 1656 ms, DOP853 433 ms (same tolerance) |
| same, eval'd derivative under `native` | 2.60 ms/crossing | |
| same, hand-written derivative / under `native` | 2.60 / 2.54 ms/crossing | |
| DP45 integrator alone, 23276 steps | 368 ms (16 µs/step); `native` on the integrator: 340 ms | |
| Hénon-Heiles sections in ch3 (1500 + 2200 points) | 3.5 s + 5.7 s | |
| driven pendulum section (3000 strobes) | 1.7 s | |
| spin-orbit section (1080 orbits of the moon) | 1.6 s | |
| double pendulum Lagrange equations, symbolic, simplified | 5.7 ms | sympy: 71 ms (expand only), 1180 ms with `simplify` |
| top Hamiltonian (Legendre transform with a 3×3 symbolic mass matrix) | 1.1 ms | |
| Jacobi identity for three literal functions of a 2-DOF state | 13.8 ms | |
| pendulum Lie series to order 4 / 6 / 8 | 1.3 / 2.9 / 6.6 ms | |

What the numbers say: the symbolic side is fast (canonical forms in hash maps, no general `simplify`); numerically the
derivative function costs little once compiled, and the integrator's own vector arithmetic (`mapv`, `vaxpy` over 7
stages) dominates. `native` and `-c` do not help that part: the `eval`'d code runs in the VM even inside a `-c`
program, and the integrator works on vectors, which the fast tier does not cover. `-c` builds take over a minute per
chapter (the whole library becomes C) for no gain.

`-O` and plain print different last digits in a few floats (ch2's Euler-equation check: `...6243` vs `...6246`).
Not explained: the first `gensym` is `g__0` in both modes, and two plain runs print identical output. Probably the
optimizer orders some float operations differently, or a differential's terms (a hash map keyed by gensym'd tags)
are summed in a different order.

## Warts, ranked by what they cost

1. **Tagged values cannot be called (no applicable objects).** scmutils' operators and structures are procedures:
   `((D f) t)`, `(((partial 1) L) local)`, `((expt D 2) f)`, `((up f g) t)`.
   ```
   (#up [(fn [x] x)] 1)   ; error: not a function: #up [#fn] [:type]
   ```
   Consequences: `D` and `partial` are plain functions, so operator algebra needs a second, tagged form (`D-op`,
   `partial-op`) and an explicit `(ap op f x)`; `(up f g)` of functions returns a function (so `((up x y) t)` works)
   while `(down f g)` stays a structure that needs `ap` (an asymmetry that came from this workaround: the Noether
   integral in 1.8 is a `(down f g h)` and is applied with `m/ap`); every library function that may receive a
   structure of functions calls `ap` instead of applying. A way to make a tagged value callable (a tag-to-function
   table consulted when a non-function is called, as the generics table of Revision 2 imagined) would remove all of
   this.

2. **The arithmetic cannot be extended.**
   ```
   (defn + [a b] a)   ; error: + is closed and cannot be redefined [:type]
   (defn sin [x] x)   ; error: sin is closed and cannot be redefined [:type]
   ```
   The generic arithmetic is `g+ g- g* g/ g-sin ...`, and to write the book's formulas as printed a macro walks the
   code and renames symbols (`m/define`, `m/sicm`). Costs: formulas outside the macro must say `m/g*`; the walker
   renames by name without knowing about scope, so a parameter with a library's name is captured:
   `(m/define (f velocity) (+ velocity 1))` expands to `(defn f [velocity] (m/g+ m/velocity 1))`; numeric code pays a
   dispatch on every operation (64× slower than the compiled expression on the ODE above). The Revision 2 plan (a
   sealed generics table consulted on a built-in's miss) is what this needed: `(+ 'a 1)` would then reach `g+`.

3. **No rationals, and no syntax for them.**
   ```
   '1/2      ; error: line 1: bad number 1/2 [:syntax]
   (/ 1 2)   ; 0.5
   ```
   Exact coefficients are essential for readable results (`(* 1/2 m (expt v 2))`), so the library has its own
   `#q [n d]` rationals with int/float contagion. Formulas say `(/ 1 2)`, and results print `(/ 1 2)` (wart 5).
   Integers are fixed-size and overflow raises (`(* 3037000500 3037000500)` -> `error: integer overflow`), so a long
   exact computation could fail; none here did.

4. **`lunula --test --accept` overwrites expected values that were present and failing.** Twice an `--accept` run
   (meant to fill in new tests) silently replaced a correct expectation: `(test (< E-drift 1e-9) true)` became
   `false`, and `(test (m/show (g- a b)) (up 0 0 0))` became a 600-character wrong expression from a simplifier bug.
   With no commit there was no git diff to catch it. Repro: a file `(test (+ 1 1) 3)` `(test 5)`;
   `lunula --test --accept` reports "0 passed, 1 failed, 1 to fill in", "wrote 2 expected values", and the file is
   now `(test (+ 1 1) 2)` `(test 5 5)`. An `--accept-missing` mode would be safe.

5. **A printed symbol may not read back, and `--accept` writes it.** The first printer showed halves as the symbol
   `1/2`. Repro: a file `(test (symbol "1/2"))`; `--test --accept` writes `(test (symbol "1/2") 1/2)`, and the next
   run stops with `error: line 1: bad number 1/2 [:syntax]` (in ch1.lun this happened at line 126). `pr-str` of a symbol could escape (or refuse) names
   that do not read back.

6. **`lunula -c`: a library macro cannot read the library's `def`s.**
   ```
   ;; lib.lun
   (def tbl {'+ 'plus})
   (defn f [x] (get tbl x x))
   (defmacro m1 [x] (list 'quote (f x)))
   ;; main.lun
   (import "lib.lun" :as l)
   (*println* (l/m1 +))
   ```
   `lunula main.lun` prints `plus`; `lunula -c main.lun out` stops with `error: undefined: l/tbl`. Functions are
   available at compile time, plain values are not. The macro's tables became zero-argument functions.

7. **Memoization (and so streams) never caches a computation that calls `gensym`.** Forward-mode differentiation
   needs fresh tags, and `gensym` counts as asking the outside world, so `memoize` keeps nothing:
   ```
   (let [m (memoize (fn [x] [x (gensym)]))] (= (m 1) (m 1)))        ; false
   (def s (iterate (fn [x] (gensym) (reduce + x (range 200000))) 0))
   (ltake 6 s) (ltake 6 s)                                            ; 3.9 ms, then 4.0 ms again
   ```
   With a pure step the second `ltake` takes 0.0 ms. scmutils represents power series (Lie series, `exp` of an
   operator) as infinite streams; here a stream of Lie-series terms recomputes all its terms on every traversal, so
   `Lie-transform` takes an explicit order and builds a vector instead. A pure source of fresh tags (or a way to tell
   `memoize` that a tag counter is harmless) would allow series as streams.

8. **`-c` builds are slow and did not speed up any chapter.** 48-71 s to build each file; run time equal to the
   interpreter's or slightly slower, for the symbolic chapters (ch5, ch6) as well as the numerical ones. For the
   integration chapters part of the reason is that the hot derivative is produced by `eval` at run time (so runs in
   the VM) and the integrator works on vectors of floats, which the fast tier does not cover; `native` on the
   integrator gains 8%. Why the symbolic code gains nothing was not investigated.

9. **No local recursive function without a name.** `(let [cols (fn [d x] ... (cols ...))] ...)` ->
   `error: undefined: cols`. Writing `(fn cols [d x] ...)` works; the error could suggest it. (No `letrec`, by
   design.)

10. **`reduce` needs an initial value** (hit twice: summing vectors, and a power by repeated multiplication):
    `(reduce + [1 2 3])` -> `error: reduce: expected 3 arguments, got 2 [:arity]`. Clear message, but in generic
    code the natural identity element (an empty sum of structures) does not exist, so the first element had to be
    split off by hand.

11. **`mod` and `rem` take integers only.** `(mod 7.5 2.0)` -> `error: expected integers [:type]`. Angle wrapping is
    `(- a (* b (floor (/ a b))))` in five files.

12. **Missing math functions:** `asin`, `acos`, `sinh`, `cosh` (`(asin 0.5)` -> `undefined: asin`, hint `sin`), and
    `atan` takes one argument (`(atan 1 2)` -> `atan: wrong number of arguments (2)`; two is `atan2`). Written in mech.lun from `atan2`, `exp`, `sqrt`.

13. **Misleading hint for `ref`.** Outside the rewriting macro, `(ref s 0)` (scmutils' structure access) gives
    `hint: there is no ref; use (hold v (fn [*st*] body)) ...`, pointing at state cells. Here it meant "you forgot the
    `m/` prefix"; the hint could mention imported names with that suffix (`m/ref`).

14. **Imports are always prefixed.** `(import "mech.lun" :as m)` gives `m/up`, `m/D`; there is no way to bring a
    library's names in unprefixed, which the book's style (and any DSL) wants. The rewriting macro does it for the
    names it knows, using a backquoted probe to learn the importer's prefix
    (`(name `%probe)` -> `"m/%probe"`): it works, but it is a trick.

## Design notes

**Generic arithmetic without extensible built-ins.** Every generic value has a kind: number (int, float, or the
library's `#q` rational), symbolic (`#x`), differential (`#d`), function, operator (`#op`), matrix (`#mat`),
structure (`#up`/`#down`). Binary operations dispatch on the pair of kinds in a fixed priority (structure > matrix >
operator > function > differential > symbolic > number), with a fast path first for two plain numbers. Being
immutable cost nothing here: every value is a fresh map or vector, and the maps double as canonical forms.

**Symbolic expressions are canonical, not simplified on demand.** An expression is a map from monomial to
coefficient; a monomial is a map from kernel to a rational exponent. Kernels are symbols, applications `(sin X)` /
`((D x) t)` whose arguments are values, and `[:pow Q]`, a sum raised as a whole (so `sqrt(x²+y²)` is a kernel and
its square multiplies back out). Because the representation is canonical, `=` and hashing are structural equality,
and Lunula's content-hashed maps do the collecting of like terms for free; the hash of a symbol is by name, so the
canonical sign choice is stable across runs. `simplify` adds only sin²+cos²=1 (rewrite cos² or sin², keep whichever
has fewer terms) and re-evaluates kernels after simplifying their arguments. That was enough for every result in the
book's chapters 1-3 and 5-7 that I tried to come out in the form I recall from the book (double pendulum: cos θ cos φ + sin θ sin φ
is not folded into cos(θ-φ)). Division by a sum is never cancelled (no polynomial gcd); it did not matter here.

**Forward-mode derivatives with tagged infinitesimals.** A differential maps a sorted vector of tags to a coefficient.
`(D f)` makes a fresh tag per application (from `gensym`), perturbs the argument, and extracts that tag's
coefficient; nested `D` and perturbation confusion are handled by the distinct tags (`basics.lun` checks the
classic `d/dx (x · d/dy (x + y))` = 1). Functions of a differential apply the chain rule on the newest tag; literal
functions apply it themselves and name their derivatives `((D x) t)`, `(((partial 0) V) x y)`, with mixed partials
sorted so they commute. The derivative of a function returning a function wraps the extraction (the simple
approach, which has the known tag-confusion bug for higher-order cases; not hit here).

**Numerics through `eval`.** To integrate equations of motion quickly, the state derivative is evaluated once on a
state of fresh symbols, simplified, printed as a Lunula `(fn [t [y0 y1 ...]] [...])` and `eval`'d. This is the
scmutils "compile" step, and it is 64× faster than running the generic arithmetic on floats. `eval` works inside
`-c` programs too.

**What Lunula could add:**
- callable tagged values (a function per tag, consulted when a non-function is applied): operators and structures of
  functions as in scmutils (wart 1);
- the sealed generics table on a built-in's miss, so `+`, `*`, `sin` reach user methods for tagged values (wart 2);
- rationals, or at least a reader syntax that a library can take over (wart 3);
- `--accept` that only fills in missing answers, and printing that refuses unreadable symbols (warts 4, 5);
- library `def`s visible to macros under `-c` (wart 6);
- a fresh-tag source that `memoize` treats as pure, so lazy series work (wart 7);
- `asin`, `acos`, `sinh`, `cosh`, float `mod` (warts 11, 12);
- an unprefixed import (`:refer`), for DSL-style libraries (wart 14).

## Where this stopped, and what is next

See the coverage tables: every chapter has its main worked examples running and checked; not reached (plan budget) are 1.10
derivative constraints, ch2 quaternions and exercises, 4.4 integrable systems and
invariant-curve search, 5.x reduced phase space and integral invariants, 7.x secular terms and many degrees of
freedom, and most exercises. Next steps in that order: 4.4 integrable systems and an invariant-curve search by rotation number
(ch4), integral invariants and reduced phase space (ch5), secular terms (ch7), then the remaining exercises chapter
by chapter.
