<!-- markdownlint-disable MD033 -->
# antomata

`antomata` is a **C++23** implementation of a generalized cellular automaton featuring a fractal (Hilbert‑ordered) tree representation instead of a traditional quadtree.  It demonstrates how to build a cache‑efficient, canonicalized data structure to evolve a “turmite” (Langton‑style ant) over a theoretically unbounded plane.

The project uses modern C++ features: smart pointers, ranges, bit manipulation and memoized data structures.  It also includes hooks for future multi‑threading via `std::jthread` and shards the canonicalization map to minimize lock contention.

## Features

- **Fractal Tree Data Structure** – Nodes store four children in Hilbert order with compact metadata packed into a 32‑bit field.  
- **Cache Coherence** – All nodes are stored in a contiguous `std::vector` (`NodeArena`) for better spatial locality.  
- **Canonicalization** – Identical subtrees are deduplicated via a keyed cache, improving memory usage and enabling memoization.  
- **Rule‑Driven Turmite** – Uses customizable rules with turn and state transitions to support Langton’s ant and multi‑state turmites.  
- **Simplified Runner** – Includes a small demonstration that runs an ant for 1,000 steps, updating the world and printing node statistics.  
- **Prepared for Concurrency** – Canonicalization shards are protected by reader/writer locks, and the code is ready for future multi‑threaded extensions.  

This is not a complete drop‑in replacement for the original Hashlife‑like implementation; rather, it illustrates a new architecture emphasizing clarity, modern C++ idioms and cache efficiency.  You can layer more sophisticated memoization and skipping on top of this foundation.

## Build Instructions

1. **Install dependencies**.  You need a compiler that supports C++23 (for example, GCC 12+, Clang 16+, or MSVC 2022+) and CMake 3.16+.  See `setup.sh` for a one‑liner on Debian/Ubuntu.
2. **Clone or download this repository** and open a terminal in its root.
3. **Configure and build** using CMake:

   ```bash
   cmake -S . -B build
   cmake --build build --config Release
   ```

4. **Run** the program:

   ```bash
   ./build/antomata
   ```

   It will simulate 1,000 steps of the default rule and print a summary of allocated nodes.

To adjust the number of steps or customize the automaton, edit `src/refactored_main.cpp`.  You can also extend `Rule` to support more cell states or incorporate different turning logic.

## Project Structure

```
antomata/
├── CMakeLists.txt       # Build system definition
├── README.md            # This file
├── setup.sh             # Environment setup helper
├── .gitignore           # Ignore generated files
└── src/
    └── refactored_main.cpp  # Core implementation and entry point
```

## License

The code in this repository is provided for educational purposes.  Feel free to experiment and extend it.  If you use it in another project, please attribute appropriately.
