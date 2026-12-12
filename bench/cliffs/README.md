# Cliffs

Small programs, one per place where a natural way of writing something was once much slower than another (the
warts in `experiments/warts-*.md`). Each prints a checksum. `bench/track.sh` times them with the rest, so a cliff
that comes back shows as a ratio well above 1.

| program | the shape | was |
|---|---|---|
| `vk` | `(-> v (assoc j (v k)) (assoc k (v j)))`: indexing by calling the vector inside an update chain | 4x `get` (AoC 2020 #2) |
| `memo` | `(memoize (fn [table k] ...))` with a big map as the argument | 140x a cache in a `hold` (AoC 2025 #1) |
| `vecview` | `(conj (vec (rest q)) (first q))`: a queue rotated through `vec` of a view | 1.5-10x without `vec` (AoC 2020 #3) |
