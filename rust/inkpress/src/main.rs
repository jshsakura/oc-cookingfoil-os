//! inkpress <in> <out>
//!   in:  u32 pictures, then per picture u16 w, u16 h, then w x h bytes of 0..15
//!   out: u32 model size, the model, then per picture u32 where it begins, and one more, the end;
//!        then the packed pictures. Little endian. Every picture is unpacked again and compared.
//!
//! inkpress outlines <in> <out> <grid> <loose>: the outlines of tools/world_font.py, as src/outline.rs reads them.
use inkpress::{outline::press, pack, unpack};

fn main() {
    let args: Vec<String> = std::env::args().collect();
    if args[1] == "outlines" {
        let letters = press::read(&std::fs::read(&args[2]).expect("the outlines"));
        let grid = args[4].parse().expect("the grid");
        let letters = press::shape(&letters, 1000, grid, args[5].parse().expect("how loose"));
        let file = press::press(&letters, grid);
        press::check(&letters, &file);
        return std::fs::write(&args[3], file).expect("the packed file");
    }
    let d = std::fs::read(&args[1]).expect("the pictures");
    let count = u32::from_le_bytes(d[..4].try_into().unwrap()) as usize;
    let (mut at, mut set) = (4, Vec::new());
    for _ in 0..count {
        let w = u16::from_le_bytes([d[at], d[at + 1]]) as usize;
        let h = u16::from_le_bytes([d[at + 2], d[at + 3]]) as usize;
        set.push(pack::Picture { w, h, px: d[at + 4..at + 4 + w * h].to_vec() });
        at += 4 + w * h;
    }
    // Few guesses cost little themselves, many fit better: take what is smallest together.
    let (model, packed) = [32, 64, 96, 128, 192, 256]
        .into_iter()
        .map(|n| {
            let model = pack::learn(&set, n);
            let packed: Vec<Vec<u8>> = set.iter().map(|p| pack::pack(&model, p)).collect();
            (model, packed)
        })
        .min_by_key(|(m, p)| m.len() + p.iter().map(Vec::len).sum::<usize>())
        .unwrap();
    let mut out = (model.len() as u32).to_le_bytes().to_vec();
    out.extend(&model);
    let (mut start, mut body) = (0u32, Vec::<u8>::new());
    for (p, b) in set.iter().zip(&packed) {
        out.extend(start.to_le_bytes());
        body.extend(b);
        start += b.len() as u32;
        let mut back = vec![0; p.px.len() / 2 + 1];
        unpack(&model, b, p.w, p.h, &mut back).expect("it unpacks");
        assert!(p.px.iter().enumerate().all(|(k, &v)| v == back[k / 2] >> (if k & 1 == 0 { 4 } else { 0 }) & 15), "it is the same picture");
    }
    out.extend(start.to_le_bytes());
    eprintln!("{count} pictures, {} bytes at four bits: model {} + {}", set.iter().map(|p| p.px.len().div_ceil(2)).sum::<usize>(), model.len(), body.len());
    out.extend(body);
    std::fs::write(&args[2], out).expect("the packed file");
}
