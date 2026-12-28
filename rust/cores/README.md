# Consoles in Rust

Each folder here is one console, written once for the round watch (ESP32-S3) and the tablet (ESP32-P4). The contract is
`core/foil_core.h`, explained in `docs/PLUGINS.md`; `rust/foilcore` turns it into a Rust trait, so a core needs no
`unsafe` beyond saying that its memory may begin as zeros. `demo` is the smallest one there is.

## Begin one

1. Copy `demo` to `gb` (letters and digits), and name the package `gb-core` in its `Cargo.toml`.
2. Fill in `Machine`, and end the file with `foil_core!(foil_core_gb, GameBoy);`.
3. Play it on any Linux machine, a Raspberry Pi included. Neither the system nor a board is needed:

       cargo run --release --example run -- game.gb 600
       cargo run --release --example run -- cpu_instrs.gb 3000 --idle
       cargo test

   The first says how much memory it takes and how long a frame lasts, writes `last.bmp` and `sound.wav`, and holds the
   core to the rules: the same keys give the same picture and sound, a spot goes back exactly, a frame that nobody sees
   changes nothing, and it stays inside its memory. `--idle` presses nothing, as test cartridges want it.

A core may live in a repository of its own. It then asks for the crate like this:

    foilcore = { git = "https://github.com/jshsakura/oc-cookingfoil-os" }

## Plug it in

1. In `rust/inkpress/Cargo.toml`: `core-gb = ["dep:gb-core"]` and `gb-core = { path = "../cores/gb", optional = true }`.
2. In `rust/inkpress/src/lib.rs`: `#[cfg(feature = "core-gb")] extern crate gb_core as _;`.
3. Build with it: `FOIL_CORES_PLUGGED="gb" idf.py reconfigure build`. To keep it, name it in `foil_rust(... CORES gb)`.

Or as a file, which costs the firmware nothing and is in memory only while it plays (the tablet; docs/PLUGINS.md):
`FOIL_CORES_FILED="gb" idf.py reconfigure build` makes `build/cores/gb.core`.

A core that is plugged in goes before the one built in for the same files. On a device it is said to be refused,
`CORE refused foil_core_gb`, when its contract, its picture or its memory does not fit.

## Limits

| | |
|---|---|
| Picture | at most 466 x 466, RGB565 |
| Sound | 32000 pairs a second, at most 1200 a frame |
| `Quick` | at most 256 KB; keep it under 64 KB to have it in the chip's own memory |
| `Big` | at most 16 MB on the tablet; the watch has 8 MB for everything, the game too |
| Spot | at most 4 MB |
| Stack | nothing large on it: a few KB |
| `std` | not there on the devices |

Only code whose license allows it goes here. What may not be sold belongs into the private repository of cores.
