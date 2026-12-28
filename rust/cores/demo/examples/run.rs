//! cargo run --release --example run -- <game> [frames] [--idle]
fn main() {
    foilcore::run::main(&demo_core::foil_core_demo);
}
