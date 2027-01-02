//! The writing half: learns the chances from all the letters, then packs each with them.
use super::*;
use kurbo::{simplify::{simplify_bezpath, SimplifyOptLevel, SimplifyOptions}, BezPath, CubicBez, ParamCurve, ParamCurveNearest, PathEl, Point};

pub struct Letter {
    pub code: u32,
    pub width: u16,
    pub contours: Vec<([i16; 2], Vec<Piece>)>,
}

/// Reads what tools/world_font.py writes.
pub fn read(d: &[u8]) -> Vec<Letter> {
    let i16_at = |at: usize| i16::from_le_bytes([d[at], d[at + 1]]);
    let count = u32_at(d, 0).unwrap();
    let mut at = 4;
    (0..count)
        .map(|_| {
            let (code, width, contours) = (u32_at(d, at).unwrap() as u32, u16_at(d, at + 4).unwrap() as u16, u16_at(d, at + 6).unwrap());
            at += 8;
            let contours = (0..contours)
                .map(|_| {
                    let start = [i16_at(at), i16_at(at + 2)];
                    let pieces = u16_at(d, at + 4).unwrap();
                    at += 6;
                    let mut now = start;
                    let pieces = (0..pieces)
                        .map(|_| {
                            let points = d[at] as usize;
                            at += 1;
                            let mut p = Piece::default();
                            for i in 0..points {
                                let q = [i16_at(at), i16_at(at + 2)];
                                at += 4;
                                p.d[i] = [q[0] - now[0], q[1] - now[1]];
                                now = q;
                            }
                            p.kind = match (points, p.d[0]) {
                                (3, _) => CURVE,
                                (_, [_, 0]) => ACROSS,
                                (_, [0, _]) => DOWN,
                                _ => LINE,
                            };
                            p
                        })
                        .collect();
                    (start, pieces)
                })
                .collect();
            Letter { code, width, contours }
        })
        .collect()
}

/// A letter as it was drawn, on the fine grid it came on.
fn drawn(l: &Letter) -> Vec<Vec<CubicOrLine>> {
    l.contours.iter().map(|(start, pieces)| {
        let mut now = Point::new(start[0] as f64, start[1] as f64);
        pieces.iter().map(|p| {
            let mut at = now;
            let q = p.d.map(|d| { at += (d[0] as f64, d[1] as f64); at });
            let from = std::mem::replace(&mut now, at);
            if p.kind == CURVE { CubicOrLine::Curve(CubicBez::new(from, q[0], q[1], q[2])) } else { CubicOrLine::Line(from, at) }
        }).collect()
    }).collect()
}

#[derive(Clone, Copy)]
enum CubicOrLine {
    Curve(CubicBez),
    Line(Point, Point),
}

/// Says a run of curves that go over into each other with as few as stay within `loose` of it.
fn fewer(run: &[CubicBez], loose: f64) -> Vec<CubicBez> {
    let mut path = BezPath::new();
    path.move_to(run[0].p0);
    run.iter().for_each(|c| path.curve_to(c.p1, c.p2, c.p3));
    let options = SimplifyOptions::default().opt_level(SimplifyOptLevel::Optimize).angle_thresh(0.06);
    let mut now = run[0].p0;
    let mut out = vec![];
    for e in simplify_bezpath(path, loose, &options) {
        match e {
            PathEl::MoveTo(p) => now = p,
            PathEl::LineTo(p) => { out.push(CubicBez::new(now, now.lerp(p, 1.0 / 3.0), now.lerp(p, 2.0 / 3.0), p)); now = p }
            PathEl::QuadTo(a, p) => { out.push(CubicBez::new(now, now.lerp(a, 2.0 / 3.0), p.lerp(a, 2.0 / 3.0), p)); now = p }
            PathEl::CurveTo(a, b, p) => { out.push(CubicBez::new(now, a, b, p)); now = p }
            PathEl::ClosePath => {}
        }
    }
    // It is taken only if it is no longer, joins up, and really stays where the drawing was.
    let whole = |p: f64| p.is_finite();
    let good = !out.is_empty() && out.len() < run.len()
        && out.iter().all(|c| [c.p0, c.p1, c.p2, c.p3].iter().all(|p| whole(p.x) && whole(p.y)))
        && (out[out.len() - 1].p3 - run[run.len() - 1].p3).hypot() < 0.01
        && run.iter().all(|c| (0..=8).all(|t| {
            let p = c.eval(t as f64 / 8.0);
            out.iter().map(|o| o.nearest(p, 0.01).distance_sq).fold(f64::MAX, f64::min) <= (loose * 1.5).powi(2)
        }))
        && out.iter().all(|c| (0..=8).all(|t| {
            let p = c.eval(t as f64 / 8.0);
            run.iter().map(|o| o.nearest(p, 0.01).distance_sq).fold(f64::MAX, f64::min) <= (loose * 1.5).powi(2)
        }));
    if good { out } else { run.to_vec() }
}

/// Puts letters drawn on a fine grid (`fine` to the em) on a coarse one, saying the same with
/// less wherever that stays within `loose` steps of the coarse one.
pub fn shape(letters: &[Letter], fine: u16, grid: u16, loose: f64) -> Vec<Letter> {
    let scale = grid as f64 / fine as f64;
    let on = |p: Point| [(p.x * scale).round() as i16, (p.y * scale).round() as i16];
    let slack = loose / scale;
    let one = |l: &Letter| {
        let mut contours = vec![];
        for c in drawn(l) {
            // Runs of curves without a corner between them.
            let mut plan: Vec<CubicOrLine> = vec![];
            let mut run: Vec<CubicBez> = vec![];
            for p in c.iter().map(Some).chain([None]) {
                if let Some(CubicOrLine::Curve(b)) = p {
                    let smooth = run.last().is_none_or(|a: &CubicBez| {
                        let (v, w) = (a.p3 - a.p2, b.p1 - b.p0);
                        v.hypot() > 0.0 && w.hypot() > 0.0 && v.dot(w) > 0.0 && v.cross(w).abs() <= 0.06 * v.hypot() * w.hypot()
                    });
                    if !smooth {
                        plan.extend(fewer(&std::mem::take(&mut run), slack).into_iter().map(CubicOrLine::Curve));
                    }
                    run.push(*b);
                    continue;
                }
                if !run.is_empty() {
                    plan.extend(fewer(&std::mem::take(&mut run), slack).into_iter().map(CubicOrLine::Curve));
                }
                plan.extend(p.copied());
            }
            let first = match plan.first() { Some(CubicOrLine::Curve(c)) => c.p0, Some(CubicOrLine::Line(a, _)) => *a, None => continue };
            let start = on(first);
            let (mut now, mut pieces) = (start, Vec::<Piece>::new());
            for p in plan {
                let points: Vec<[i16; 2]> = match p {
                    CubicOrLine::Line(_, b) => vec![on(b)],
                    CubicOrLine::Curve(c) => {
                        let far = |p: Point| {
                            let v = c.p3 - c.p0;
                            let d = p - c.p0;
                            if v.hypot() == 0.0 { d.hypot() } else { v.cross(d).abs() / v.hypot() }
                        };
                        let handle = ((c.p1.to_vec2() * 3.0 - c.p0.to_vec2() + c.p2.to_vec2() * 3.0 - c.p3.to_vec2()) / 4.0).to_point();
                        let off = (c.p3.to_vec2() - c.p2.to_vec2() * 3.0 + c.p1.to_vec2() * 3.0 - c.p0.to_vec2()).hypot() * 3f64.sqrt() / 36.0;
                        if far(c.p1).max(far(c.p2)) * 0.75 <= slack { vec![on(c.p3)] } else if off <= slack { vec![on(handle), on(c.p3)] } else { vec![on(c.p1), on(c.p2), on(c.p3)] }
                    }
                };
                let end = *points.last().unwrap();
                if points.iter().all(|q| *q == now) {
                    continue;
                }
                let mut piece = Piece::default();
                let mut at = now;
                for (i, q) in points.iter().enumerate() {
                    piece.d[i] = [q[0] - at[0], q[1] - at[1]];
                    at = *q;
                }
                piece.kind = match (points.len(), piece.d[0]) { (3, _) => CURVE, (2, _) => BEND, (_, [_, 0]) => ACROSS, (_, [0, _]) => DOWN, _ => LINE };
                now = end;
                // Two lines the same way are one.
                if let Some(b) = pieces.last_mut().filter(|b| b.kind < CURVE && piece.kind < CURVE) {
                    let (v, w) = (b.d[0].map(i32::from), piece.d[0].map(i32::from));
                    if v[0] * w[1] == v[1] * w[0] && v[0] * w[0] + v[1] * w[1] > 0 {
                        b.d[0] = [b.d[0][0] + piece.d[0][0], b.d[0][1] + piece.d[0][1]];
                        continue;
                    }
                }
                pieces.push(piece);
            }
            // The line back to the start goes without saying.
            if now == start && pieces.last().is_some_and(|p| p.kind < CURVE) {
                pieces.pop();
            }
            if pieces.len() > 1 || pieces.first().is_some_and(|p| p.kind >= CURVE) {
                contours.push((start, pieces));
            }
        }
        Letter { code: l.code, width: (l.width as f64 * scale).round() as u16, contours }
    };
    // Each on its own, so all the cores can do it.
    let n = std::thread::available_parallelism().map_or(4, |n| n.get()).min(12);
    std::thread::scope(|s| {
        let work: Vec<_> = letters.chunks(letters.len().div_ceil(n)).map(|some| s.spawn(move || some.iter().map(one).collect::<Vec<_>>())).collect();
        work.into_iter().flat_map(|w| w.join().unwrap()).collect()
    })
}

fn go<B: Bits>(bits: &mut B, grid: u16, l: &Letter) {
    let head = Head { contours: l.contours.len() as u16, width: l.width };
    let (contour, at) = (std::cell::Cell::new(0), std::cell::Cell::new(0));
    let got = letter(
        bits,
        grid,
        head,
        |s| {
            let start = l.contours[contour.get()].0;
            assert!(s.is_none_or(|s| s == start));
            start
        },
        |p| {
            let pieces = &l.contours[contour.get()].1;
            let now = pieces.get(at.get()).copied().unwrap_or_default();
            if let Some(p) = p {
                assert_eq!(p, now);
                at.set(at.get() + 1);
                if p.kind == END {
                    at.set(0);
                    contour.set(contour.get() + 1);
                }
            }
            now
        },
    );
    assert_eq!(got, Some(head));
}

struct Count(Vec<[u32; 2]>);
impl Bits for Count {
    fn bit(&mut self, at: usize, known: bool) -> bool {
        self.0[at][known as usize] += 1;
        known
    }
}

/// The range coder of LZMA, writing.
struct Writer<'a> {
    chances: &'a [u8],
    out: Vec<u8>,
    low: u64,
    range: u32,
}
impl Writer<'_> {
    fn carry(&mut self) {
        if self.low >> 32 != 0 {
            self.low &= u32::MAX as u64;
            for b in self.out.iter_mut().rev() {
                *b = b.wrapping_add(1);
                if *b != 0 {
                    break;
                }
            }
        }
    }
    fn end(mut self) -> Vec<u8> {
        // Of all the numbers left to choose from, the one with the most zeroes at its end: those need not be written.
        for keep in 0..=4 {
            let mask = if keep == 4 { 0 } else { u32::MAX >> (keep * 8) } as u64;
            let v = (self.low + mask) & !mask;
            if v < self.low + self.range as u64 {
                self.low = v;
                self.carry();
                self.out.extend(&(self.low as u32).to_be_bytes()[..keep]);
                break;
            }
        }
        while self.out.last() == Some(&0) {
            self.out.pop();
        }
        self.out
    }
}
impl Bits for Writer<'_> {
    fn bit(&mut self, at: usize, known: bool) -> bool {
        let bound = (self.range >> 12) * chance(self.chances[at]);
        if known {
            self.low += bound as u64;
            self.range -= bound;
            self.carry();
        } else {
            self.range = bound;
        }
        while self.range < 1 << 24 {
            self.out.push((self.low >> 24) as u8);
            self.low = self.low << 8 & u32::MAX as u64;
            self.range <<= 8;
        }
        known
    }
}

pub fn press(letters: &[Letter], grid: u16) -> Vec<u8> {
    let mut count = Count(vec![[0; 2]; CHANCES]);
    letters.iter().for_each(|l| go(&mut count, grid, l));
    let chances: Vec<u8> = count.0.iter().map(|[a, b]| if a + b == 0 { 128 } else { ((*a as f64 + 0.4) / (*a as f64 + *b as f64 + 0.8) * 256.0 - 0.5).round().clamp(0.0, 255.0) as u8 }).collect();
    if std::env::var("INK_COST").is_ok() {
        // Where the bits go, by what was being said.
        let cost = |from: usize, to: usize| (from..to).map(|i| { let [a, b] = count.0[i]; let p = chance(chances[i]) as f64 / 4096.0; a as f64 * -p.log2() + b as f64 * -(1.0 - p).log2() }).sum::<f64>() / 8.0;
        eprintln!("kinds {:.0}, same {:.0}", cost(KIND, SAME), cost(SAME, NUM));
        for (name, a, b) in [("contours", 0, 1), ("width", 1, 2), ("start x", 2, 3), ("start y", 3, 4), ("across", 4, 10), ("down", 10, 16), ("slant x", 16, 17), ("slant y", 17, 18), ("curve 1", 18, 24), ("curve 2", 24, 30), ("curve 3", 30, 36), ("bend 1", 36, 42), ("bend 2", 42, 48)] {
            eprintln!("{name}: {:.0}, signs {:.0}", cost(NUM + a * WORDS * NODES, NUM + b * WORDS * NODES), cost(SIGN + a * 9, SIGN + b * 9));
        }
    }
    let packed: Vec<Vec<u8>> = letters
        .iter()
        .map(|l| {
            let mut w = Writer { chances: &chances, out: vec![], low: 0, range: u32::MAX };
            go(&mut w, grid, l);
            w.end()
        })
        .collect();
    let mut runs: Vec<(u32, u16, u16)> = vec![];
    for (i, l) in letters.iter().enumerate() {
        match runs.last_mut() {
            Some(r) if r.0 + r.1 as u32 == l.code => r.1 += 1,
            _ => runs.push((l.code, 1, i as u16)),
        }
    }
    let mut out = b"INK1".to_vec();
    out.extend(grid.to_le_bytes());
    out.extend((letters.len() as u16).to_le_bytes());
    out.extend((runs.len() as u32).to_le_bytes());
    out.extend(&chances);
    for r in &runs {
        out.extend(r.0.to_le_bytes());
        out.extend(r.1.to_le_bytes());
        out.extend(r.2.to_le_bytes());
    }
    let mut at = 0u32;
    for some in packed.chunks(STEP) {
        out.extend(at.to_le_bytes());
        at += some.iter().map(|p| p.len() as u32).sum::<u32>();
    }
    assert!(packed.iter().all(|p| p.len() < 1024), "a letter takes less than 1024 bytes");
    out.extend(packed.iter().map(|p| p.len() as u8));
    out.extend(packed.chunks(4).map(|c| c.iter().enumerate().fold(0u8, |b, (i, p)| b | ((p.len() >> 8) as u8) << (i * 2))));
    packed.iter().for_each(|p| out.extend(p));
    let kinds = letters.iter().flat_map(|l| &l.contours).flat_map(|c| &c.1).fold([0; 6], |mut n, p| { n[p.kind as usize] += 1; n });
    eprintln!("pieces: {} across, {} down, {} slanted, {} curves, {} bends", kinds[1], kinds[2], kinds[3], kinds[4], kinds[5]);
    eprintln!("{} letters: {} for the letters, {} for the chances ({} ever used), {} in all; the largest {}",
        letters.len(), at, CHANCES, count.0.iter().filter(|c| c[0] + c[1] > 0).count(), out.len(), packed.iter().map(Vec::len).max().unwrap_or(0));
    out
}

/// Every letter comes back as it was.
pub fn check(letters: &[Letter], file: &[u8]) {
    let face = Face::new(file).expect("a typeface");
    for l in letters {
        let mut edges = vec![];
        let head = face.follow(face.find(l.code).expect("the letter"), |a, p| edges.push((a, *p))).expect("it unpacks");
        assert_eq!(head, Head { contours: l.contours.len() as u16, width: l.width });
        let mut want = vec![];
        for (start, pieces) in &l.contours {
            let mut now = *start;
            for p in pieces {
                want.push((now, *p));
                now = p.d.iter().fold(now, |a, d| [a[0] + d[0], a[1] + d[1]]);
            }
            want.push((now, Piece { kind: LINE, d: [[start[0] - now[0], start[1] - now[1]], [0; 2], [0; 2]] }));
        }
        assert!(edges == want, "U+{:04X}", l.code);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn face() -> Vec<u8> {
        std::fs::read("../../ui/assets/world.ink").unwrap()
    }

    #[test]
    fn every_letter_is_drawn_inside_its_place() {
        let file = face();
        let face = Face::new(&file).unwrap();
        let mut seen = 0;
        for code in (0x100..0x2ff0).chain(0x3000..0x3400).chain((0x4e00..0xa000).step_by(7)).chain(0xff00..0xfff0) {
            for size in [11.0, 25.0, 42.0] {
                let Some(p) = measure(&face, code, size) else { continue };
                if p.w == 0 {
                    continue;
                }
                let mut out = vec![0; (p.w * p.h) as usize];
                draw(&face, code, size, &p, &mut out, p.w as usize, &mut vec![0.0; room(&p)]).unwrap();
                assert!(size < 20.0 || out.iter().any(|&v| v > 60), "U+{code:04X} at {size}");
                seen += 1;
            }
        }
        assert!(seen > 9000, "{seen}");
    }

    #[test]
    fn a_letter_brought_alone_is_the_same() {
        let file = face();
        let whole = Face::new(&file).unwrap();
        let table = Face::table(&file[..12]).unwrap();
        assert!(table < 80_000, "{table}");
        let mut seen = 0;
        for code in (0x100..0x3400).chain((0x4e00..0xa000).step_by(5)) {
            let Some(n) = whole.find(code) else { continue };
            let (from, size) = whole.place(n).unwrap();
            assert!(size < 1024);
            let alone = Face::with(&file[..table], code, &file[table + from..][..size]).unwrap();
            let (mut a, mut b) = (vec![], vec![]);
            assert_eq!(whole.follow(n, |p, e| a.push((p, *e))), alone.follow(n, |p, e| b.push((p, *e))));
            assert!(a == b, "U+{code:04X}");
            assert!(Face::with(&file[..table], code, &file[table + from..][..size + 1]).is_none());
            seen += 1;
        }
        assert!(seen > 4000, "{seen}");
    }

    #[test]
    fn a_broken_file_is_no_more_than_wrong() {
        let good = face();
        let mut seed = 7u32;
        for round in 0..300 {
            let mut bad = good[..if round % 3 == 0 { good.len() / (round + 2) } else { good.len() }].to_vec();
            for _ in 0..200 {
                seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
                let at = (seed >> 7) as usize % bad.len().min(120_000);
                bad[at] ^= (seed >> 3) as u8 | 1;
            }
            bad[..4].copy_from_slice(b"INK1");
            let Some(face) = Face::new(&bad) else { continue };
            for code in [0x3042, 0x4e00, 0x4e8c, 0x9f98] {
                if let Some(p) = measure(&face, code, 25.0) {
                    if p.w > 0 && p.h > 0 && p.w <= 1024 && p.h <= 1024 {
                        let mut out = vec![0; (p.w * p.h) as usize];
                        let _ = draw(&face, code, 25.0, &p, &mut out, p.w as usize, &mut vec![0.0; room(&p)]);
                    }
                }
            }
        }
    }
}
