; AoC 2024 day 6: the guard's walk; part 2 puts an obstacle on each visited cell and looks for a loop. Positions are ints into the text (row stride w+1); loop detection remembers states only at turns.
(defn walk [^String text start steps extra]
  (let [n (count text)]
    (loop [p (long start) d 0 turns #{} visited (when (nil? extra) #{start})]
      (let [nxt (+ p (long (steps d)))
            ch (if (or (< nxt 0) (>= nxt n)) \newline (.charAt text nxt))]
        (cond
          (= ch \newline) [:out visited]
          (or (= ch \#) (= nxt extra))
          (let [k (+ (* p 4) d)]
            (if (contains? turns k) [:loop] (recur p (mod (inc d) 4) (conj turns k) visited)))
          :else (recur nxt d turns (if visited (conj visited nxt) visited)))))))

(let [path (first *command-line-args*)
      text (slurp path)
      w (.indexOf ^String text "\n")
      start (.indexOf ^String text "^")
      steps [(- (inc w)) 1 (inc w) -1]
      [_ visited] (walk text start steps nil)
      loops? (fn [p] (= :loop (first (walk text start steps p))))]
  (println "part1" (count visited))
  (println "part2" (count (filter loops? (disj visited start)))))
