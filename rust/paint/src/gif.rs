//! Reads a GIF, one picture after the other, onto a sheet of the size it says. It comes from who knows where: whatever
//! it claims is held against what is there, and a broken one ends or goes on from its beginning.

use crate::paper::Paper;
use crate::vinyl::{mix, plain};

const CODES: usize = 4096;
/// Larger than any of them needs to be on this glass.
pub const SIDE_MOST: usize = 1600;
pub const DOTS_MOST: usize = 1 << 20;

/// What reading takes; too large for a stack.
pub struct Room {
    before: [u16; CODES],
    last: [u8; CODES],
    stack: [u8; CODES],
}
#[derive(Clone, Copy, Debug)]
pub struct Gif {
    pub w: usize,
    pub h: usize,
    /// Where the pictures begin, and where the next one does.
    first: usize,
    at: usize,
    /// Its colours: where they are and how many.
    colors: (usize, usize),
    /// What the picture before asked to have cleared: left, top, wide, high.
    clears: Option<(usize, usize, usize, usize)>,
    /// Pictures since the beginning.
    pub count: u32,
}

/// The bytes of a picture come in short blocks.
struct Bits<'a> {
    data: &'a [u8],
    at: usize,
    left: usize,
    held: u32,
    count: u32,
}
impl Bits<'_> {
    fn next(&mut self, n: u32) -> Option<usize> {
        while self.count < n {
            if self.left == 0 {
                self.left = *self.data.get(self.at)? as usize;
                self.at += 1;
                if self.left == 0 {
                    self.at -= 1; // the end of it, seen again by whoever goes on from here
                    return None;
                }
            }
            self.held |= (*self.data.get(self.at)? as u32) << self.count;
            self.at += 1;
            self.left -= 1;
            self.count += 8;
        }
        let v = self.held & ((1 << n) - 1);
        self.held >>= n;
        self.count -= n;
        Some(v as usize)
    }
}
fn two(d: &[u8], at: usize) -> Option<usize> {
    Some(*d.get(at)? as usize | (*d.get(at + 1)? as usize) << 8)
}
/// Past the blocks that begin at `at`.
fn skip(d: &[u8], mut at: usize) -> Option<usize> {
    loop {
        let n = *d.get(at)? as usize;
        at += 1 + n;
        if n == 0 {
            return Some(at);
        }
    }
}

impl Gif {
    pub fn open(d: &[u8]) -> Option<Gif> {
        if !(d.starts_with(b"GIF87a") || d.starts_with(b"GIF89a")) {
            return None;
        }
        let (w, h, flags) = (two(d, 6)?, two(d, 8)?, *d.get(10)?);
        let colors = if flags & 0x80 != 0 { 2usize << (flags & 7) } else { 0 };
        let first = 13 + 3 * colors;
        (w > 0 && h > 0 && w <= SIDE_MOST && h <= SIDE_MOST && w * h <= DOTS_MOST && first < d.len())
            .then_some(Gif { w, h, first, at: first, colors: (13, colors), clears: None, count: 0 })
    }

    /// The next picture, onto the one before; how long it stays, in thousandths. None when there is none at all.
    pub fn step(&mut self, d: &[u8], sheet: &mut [u16], room: &mut Room) -> Option<u32> {
        let sheet = sheet.get_mut(..self.w * self.h)?;
        for _ in 0..2 {
            if let Some(ms) = self.read(d, sheet, room) {
                self.count += 1;
                // Those that ask for no wait at all are shown as browsers do.
                return Some(if ms < 20 { 100 } else { ms });
            }
            if self.count == 0 {
                return None;
            }
            (self.at, self.count, self.clears) = (self.first, 0, None);
        }
        None
    }

    fn read(&mut self, d: &[u8], sheet: &mut [u16], room: &mut Room) -> Option<u32> {
        let (mut ms, mut clear, mut disposal) = (100, None, 0);
        loop {
            match *d.get(self.at)? {
                0x21 => {
                    if *d.get(self.at + 1)? == 0xf9 && *d.get(self.at + 2)? >= 4 {
                        let flags = *d.get(self.at + 3)?;
                        ms = two(d, self.at + 4)? as u32 * 10;
                        clear = (flags & 1 != 0).then_some(*d.get(self.at + 6)?);
                        disposal = flags >> 2 & 7;
                    }
                    self.at = skip(d, self.at + 2)?;
                }
                0x2c => break,
                _ => return None,
            }
        }
        let at = self.at + 1;
        let (x, y, w, h, flags) = (two(d, at)?, two(d, at + 2)?, two(d, at + 4)?, two(d, at + 6)?, *d.get(at + 8)?);
        let mut at = at + 9;
        let mut colors = self.colors;
        if flags & 0x80 != 0 {
            colors = (at, 2 << (flags & 7));
            at += 3 * colors.1;
        }
        let mut palette = [0u16; 256];
        for (c, rgb) in palette.iter_mut().zip(d.get(colors.0..colors.0 + 3 * colors.1)?.chunks_exact(3)) {
            *c = plain((rgb[0] as u32) << 16 | (rgb[1] as u32) << 8 | rgb[2] as u32);
        }
        if self.count == 0 {
            sheet.fill(0);
        } else if let Some((x, y, w, h)) = self.clears {
            for row in sheet.chunks_exact_mut(self.w).skip(y).take(h) {
                row[x.min(self.w)..(x + w).min(self.w)].fill(0);
            }
        }
        self.clears = (disposal == 2).then_some((x, y, w, h));
        let bits = *d.get(at)? as u32;
        if !(1..=11).contains(&bits) {
            return None;
        }
        let mut from = Bits { data: d, at: at + 1, left: 0, held: 0, count: 0 };
        self.unpack(&mut from, bits, sheet, room, (x, y, w, h), flags & 0x40 != 0, &palette, clear);
        self.at = skip(d, if from.left > 0 { from.at + from.left } else { from.at })?;
        Some(ms)
    }

    #[allow(clippy::too_many_arguments)]
    fn unpack(&self, from: &mut Bits, bits: u32, sheet: &mut [u16], room: &mut Room, (x0, y0, w, h): (usize, usize, usize, usize), is_woven: bool, palette: &[u16; 256], clear: Option<u8>) {
        let (reset, end) = (1usize << bits, (1usize << bits) + 1);
        let (mut wide, mut next, mut was) = (bits + 1, end + 1, usize::MAX);
        let mut first = 0u8;
        let (mut x, mut y, mut pass) = (0usize, 0usize, 0usize);
        if w == 0 || h == 0 {
            return;
        }
        while let Some(code) = from.next(wide) {
            if code == reset {
                (wide, next, was) = (bits + 1, end + 1, usize::MAX);
                continue;
            }
            if code == end {
                return;
            }
            let mut n = 0;
            let mut c = code;
            if was == usize::MAX {
                if code >= reset {
                    return;
                }
            } else if code >= next {
                if code > next || next >= CODES {
                    return;
                }
                room.stack[0] = first;
                n = 1;
                c = was;
            }
            while c > end && n < CODES {
                room.stack[n] = room.last[c];
                n += 1;
                c = room.before[c] as usize;
            }
            if n >= CODES {
                return;
            }
            first = c as u8;
            room.stack[n] = first;
            n += 1;
            if was != usize::MAX && next < CODES {
                (room.before[next], room.last[next]) = (was as u16, first);
                next += 1;
                if next == 1 << wide && wide < 12 {
                    wide += 1;
                }
            }
            was = code;
            for &v in room.stack[..n].iter().rev() {
                let (px, py) = (x0 + x, y0 + y);
                if Some(v) != clear && px < self.w && py < self.h {
                    sheet[py * self.w + px] = palette[v as usize];
                }
                x += 1;
                if x < w {
                    continue;
                }
                x = 0;
                if !is_woven {
                    y += 1;
                } else {
                    y += [8, 8, 4, 2][pass];
                    while y >= h && pass < 3 {
                        pass += 1;
                        y = [0, 4, 2, 1][pass];
                    }
                }
                if y >= h {
                    return;
                }
            }
        }
    }
}

/// A picture over some rows of a sheet, as large as it takes to leave nothing free; what sticks out is cut off.
pub fn cover(p: &mut Paper, first: usize, whole: (usize, usize), from: &[u16], w: usize, h: usize) {
    if w < 2 || h < 2 || from.len() < w * h {
        return;
    }
    // Steps in 1/65536 of a dot, the same both ways.
    let step = (((w - 1) << 16) / whole.0.max(1)).min(((h - 1) << 16) / whole.1.max(1));
    let (left, top) = ((((w - 1) << 16) - step * whole.0) / 2, (((h - 1) << 16) - step * whole.1) / 2);
    for (y, row) in p.px.chunks_exact_mut(p.w).enumerate() {
        let v = top + (first + y) * step;
        let (at, fy) = ((v >> 16).min(h - 2) * w, (v >> 11 & 31) as u32);
        let (a, b) = (&from[at..at + w], &from[at + w..at + 2 * w]);
        let mut u = left;
        for to in row.iter_mut() {
            let (i, fx) = ((u >> 16).min(w - 2), (u >> 11 & 31) as u32);
            *to = mix(mix(a[i], a[i + 1], fx), mix(b[i], b[i + 1], fx), fy);
            u += step;
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn room() -> Box<Room> {
        Box::new(Room { before: [0; CODES], last: [0; CODES], stack: [0; CODES] })
    }
    /// Three dots by two, two pictures: made by hand with codes of three bits.
    fn small() -> Vec<u8> {
        let mut d = b"GIF89a".to_vec();
        d.extend([3, 0, 2, 0, 0x81, 0, 0]);
        d.extend([0, 0, 0, 255, 0, 0, 0, 255, 0, 0, 0, 255]);
        for (delay, dots) in [(7u8, [1u32, 1, 2, 2, 3, 3]), (0, [3, 3, 3, 1, 1, 1])] {
            d.extend([0x21, 0xf9, 4, 0, delay, 0, 0, 0, 0x2c, 0, 0, 0, 0, 3, 0, 2, 0, 0, 2]);
            // Cleared before every dot, so that no code is ever longer.
            let (mut held, mut n, mut out) = (0u64, 0, vec![]);
            for c in dots.iter().flat_map(|&c| [4, c]).chain([5]) {
                held |= (c as u64) << n;
                n += 3;
            }
            while n > 0 {
                out.push(held as u8);
                held >>= 8;
                n -= 8;
            }
            d.push(out.len() as u8);
            d.extend(out);
            d.push(0);
        }
        d.push(0x3b);
        d
    }

    #[test]
    fn pictures_come_one_after_the_other_and_begin_anew() {
        let (d, mut r, mut sheet) = (small(), room(), [0u16; 6]);
        let mut g = Gif::open(&d).unwrap();
        assert_eq!((g.w, g.h), (3, 2));
        assert_eq!(g.step(&d, &mut sheet, &mut r), Some(70));
        assert_eq!(sheet, [0xf800, 0xf800, 0x07e0, 0x07e0, 0x001f, 0x001f]);
        assert_eq!(g.step(&d, &mut sheet, &mut r), Some(100));
        assert_eq!(sheet, [0x001f, 0x001f, 0x001f, 0xf800, 0xf800, 0xf800]);
        assert_eq!(g.step(&d, &mut sheet, &mut r), Some(70));
        assert_eq!(sheet[2], 0x07e0);
    }

    #[test]
    fn a_broken_one_harms_nobody() {
        let whole = small();
        let mut r = room();
        let mut seed = 7u32;
        for i in 0..4000usize {
            let mut d = whole.clone();
            if i < whole.len() {
                d.truncate(i);
            } else {
                for _ in 0..3 {
                    seed = seed.wrapping_mul(1103515245).wrapping_add(12345);
                    let at = 13 + (seed >> 8) as usize % (d.len() - 13);
                    d[at] = (seed >> 16) as u8;
                }
            }
            let Some(mut g) = Gif::open(&d) else { continue };
            let mut sheet = vec![0u16; g.w * g.h];
            for _ in 0..5 {
                if g.step(&d, &mut sheet, &mut r).is_none() {
                    break;
                }
            }
        }
    }

    /// GIF=<file> OUT=<folder> cargo test --release -- --ignored a_real_one : what was read, for comparing.
    #[test]
    #[ignore]
    fn a_real_one() {
        let d = std::fs::read(std::env::var("GIF").unwrap()).unwrap();
        let (mut g, mut r) = (Gif::open(&d).unwrap(), room());
        let mut sheet = vec![0u16; g.w * g.h];
        for i in 0..std::env::var("N").map_or(10, |n| n.parse().unwrap()) {
            let ms = g.step(&d, &mut sheet, &mut r).unwrap();
            let raw: Vec<u8> = sheet.iter().flat_map(|c| c.to_le_bytes()).collect();
            std::fs::write(format!("{}/{i}-{}x{}-{ms}.raw", std::env::var("OUT").unwrap(), g.w, g.h), raw).unwrap();
        }
    }
}
