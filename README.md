# 4OQU-LOCK

C++ research tools for analyzing **4OQU-LOCK (Yon-o-clock)**, a two-player
imperfect-information board game with a 4-by-4 board and a piece-locking mechanism.

The implementation uses zero-suppressed decision diagrams (ZDDs) to assign
configuration IDs, constructs outcome databases by backward analysis, and
constructs reachability tables by forward expansion. Separate tools inspect
configurations, summarize outcomes and locked pieces, and validate the results.

## Requirements and build

- A Linux or compatible Unix environment
- GNU Make
- A C++14 compiler with GNU extensions (the sources use variable-length arrays)
- POSIX thread support
- Bash for the example batch commands

Run commands from the repository root:

```bash
make
mkdir -p data/db data/db_reachability data/output
```

Executables are written to `bin/`. An individual tool can be built with, for
example, `make bin/lookup`.

The default build uses `-O2 -Wall -pthread` and **keeps assertions enabled**.
For a debug build, run `make debug` without parallel make; it cleans the
executables and builds with debug symbols and optimization disabled.
`make clean` removes files under `bin/`, not database files.

Header dependencies are not tracked by the current Makefile. After editing
headers, rebuild with `make -B` or run `make clean` followed by `make`.

## Iterations, viewpoints, and labels

An iteration is the number of turns already played. Supported analysis layers
are **0 through 15**. White moves on even iterations and Black on odd iterations.

The viewpoint argument is independent of whose turn it is:

| Argument | Viewpoint |
| --- | --- |
| `0` | White |
| `1` | Black |

Outcome labels are relative to this viewpoint:

| Code | Symbol | Meaning |
| --- | --- | --- |
| 0 | `v_unknown` | Unknown |
| 1 | `v_win` | Forced win |
| 2 | `v_loss` | Forced loss |
| 3 | `v_draw` | Draw |
| 4 | `v_no_loss` | No loss |
| 5 | `v_no_win` | No win |

These are configuration-based outcome labels. The tools do not, by themselves,
establish a solution over every strategy that can depend on the complete history.

## Database locations and format

| Directory | Contents |
| --- | --- |
| `data/db/` | Outcome databases |
| `data/db_reachability/` | Reachability databases |
| `data/output/` | Suggested location for text reports and logs |

Outcome files are named `white_table_T.bin` and `black_table_T.bin`, where
`T` is the iteration. Reachability files add the prefix `reachability_`,
for example `reachability_white_table_0.bin`.

Every file has an eight-byte header:

| Byte(s) | Meaning |
| --- | --- |
| 0 | Reserved; must be zero |
| 1 | Remaining placements, `16 - T` |
| 2-7 | Configuration count as a six-byte little-endian integer |

Payload entries are packed from the least significant bits of each byte.
The final byte is padded with zero bits if necessary.

| Table | Bits per entry | Entry layout |
| --- | --- | --- |
| Reachability | 1 | 0 unreachable, 1 reachable |
| Outcomes, iterations 0-12 | 8 | Low 3 bits: label; high 5 bits: game length |
| Outcomes, iterations 13-15 | 4 | Low 2 bits: label; high 2 bits: game length |

Game lengths are stored for wins and losses. Database headers do not record
the bit width; select the correct iteration and table type when reading them.
Configuration IDs depend on both the viewpoint and the iteration.

The repository does not include a complete set of result databases. Provide
existing files or construct them before running reports that depend on them.

## Constructing outcome databases

```bash
./bin/main ITERATION VIEWPOINT
```

For example:

```bash
./bin/main 15 0 > data/output/analysis_white_15.txt 2>&1
./bin/main 15 1 > data/output/analysis_black_15.txt 2>&1
```

Build layers in descending iteration order. For iterations below 15, analysis
reads the next iteration's databases for **both viewpoints**. At iteration 15,
moves end the game directly, so next-layer labels are not needed.

The selected output file is replaced when a layer finishes. Existing entries
are loaded into the parent table, but the layer's configurations are processed
again. Do not run multiple writers for the same file.

Each analysis uses seven worker threads and a coordinator. Later layers contain
billions of indexed configurations and can require substantial memory and time;
choose concurrency according to available resources.

A full descending batch, once resources and output directories are prepared:

```bash
for ((turn=15; turn>=0; --turn)); do
    ./bin/main "$turn" 0 > "data/output/analysis_white_${turn}.txt" 2>&1 || break
    ./bin/main "$turn" 1 > "data/output/analysis_black_${turn}.txt" 2>&1 || break
done
```

Some supplied construction scripts retain older executable names or argument
lists. In particular, `scripts/run_maketable.sh` calls `bin/main_heiretsu2`,
which the current Makefile does not build. Use the commands above for the current
interface.

## Constructing reachability tables

Initialize iteration 0, then build subsequent layers in ascending order:

```bash
for viewpoint in 0 1; do
    ./bin/buildReachabilityTable 0 "$viewpoint" || break
    for turn in {1..15}; do
        ./bin/buildReachabilityTable "$turn" "$viewpoint" || break
    done
done
```

All iteration-0 configurations are marked reachable. Each later layer expands
legal actions from the previous layer of the same viewpoint. Terminal parents
are not expanded. A missing previous-layer database is an error.

If a target reachability file already exists, its set bits are preserved and
additional reachable entries are added. The reported final count includes both.
Use a separate database directory or move existing target files aside when a
fresh reconstruction is required.

To display every configuration marked unreachable:

```bash
./bin/boardCheck 1 0
```

This can produce a large amount of output. It is a table inspection tool, not
an independent proof of reachability.

## Inspecting a configuration

```bash
./bin/lookup ITERATION VIEWPOINT POSITION
./bin/lookup_child ITERATION VIEWPOINT CONFIGURATION_ID
```

`lookup` prints the configuration ID, position, and stored outcome label.
`lookup_child` displays child-action diagnostics; it is not a replacement
for the complete validation program.

The position notation contains six slash-separated rows:

- An eight-character opponent hand
- Four board rows, each describing four cells
- An eight-character player hand

Hand characters are `.`, `W`, `B`, and `U` (hidden color).
Board cells use `W.`, `B.`, `WW`, `WB`, `BW`, or `BB`, written
bottom piece first. Digits `1` through `4` represent runs of empty cells.
The hand rows follow internal slot order; the player hand in the printed board
is displayed in reverse order. The position must belong to the selected ZDD.

## Statistics

Reachable outcome counts and win/loss length distributions for one layer:

```bash
./bin/reachable_result_statistics 0 0 > data/output/reachable_white_0.txt
```

This report includes reachable terminal configurations.

Outcomes for reachable **nonterminal** configurations, across iterations 0-15
and both viewpoints:

```bash
./bin/nonterminal_outcome_stats > data/output/nonterminal_outcomes.txt
```

The tool loads the outcome and reachability tables for one iteration/viewpoint
at a time and releases them before moving on to the next pair. The report
contains tab-separated result rows together with ZDD and table-loading messages;
the complete output is not a clean TSV file.

Locked-piece counts for one layer:

```bash
./bin/locked_piece_stats 0 0 > data/output/locked_white_0.txt
```

This reports reachable and winning configuration counts by the numbers of
locked White and Black pieces, with a second section excluding terminal
configurations. A bottom piece covered by another piece is counted as locked.
`bash scripts/run_locked_piece_stats.sh` runs this report for all 16 layers
and both viewpoints.

The statistics tools require the relevant result and reachability files.
Their shared `Table` constructor initializes missing inputs to zero, so missing
files can yield misleading empty or Unknown reports. Check that all required
files exist; a report finishing successfully is not proof that its inputs existed.

## Validation

```bash
./bin/validation ITERATION VIEWPOINT
```

The default mode independently enumerates the ZDD paths, compares decoded
configurations, checks ID round trips, and then verifies assigned parent labels
against child outcomes. To skip path enumeration and run only label checks:

```bash
./bin/validation 0 0 --labels-only
```

Label validation requires the selected outcome database and, below iteration 15,
the next layer for both viewpoints. It checks file sizes and headers before
loading. It returns a nonzero exit status on missing files or detected
inconsistencies. Nonterminal Unknown labels are skipped and counted, so a
successful run does not establish that every configuration has been classified.
The checker validates label support; it does not validate stored game lengths.

Unreduced path enumeration can be much slower than the number of final
configuration IDs suggests. Full validation is intended as an offline task.

## Source layout

| Path | Responsibility |
| --- | --- |
| `src/analysis/` | Outcome construction and reachable outcome reporting |
| `src/reachability/` | Reachability construction and unreachable-position display |
| `src/lookup/` | Configuration lookup, child diagnostics, and statistics |
| `src/validation/` | ZDD and parent-child label checks |
| `src/common/node.hpp`, `node.cpp` | ZDD node states and placement constraints |
| `src/common/zdd_yonoku.hpp`, `zdd_yonoku.cpp` | Configuration indexing |
| `src/common/posi_yonoku.hpp`, `posi_yonoku.cpp` | Position representation and game operations |
| `src/common/table.hpp`, `table.cpp` | Packed table storage and binary I/O |

Legacy Position helpers are retained in the sources and are identified in
comments. Use `Position()` followed by `load_configuration()` and
`generate_legal_actions()` in new callers.
