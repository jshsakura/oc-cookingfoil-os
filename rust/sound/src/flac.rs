//! FLAC, frame by frame. Up to 24 bits and 5760 samples a side; of more than two sides the first two are heard.

use crate::{Piece, FULL, MOST};

const LONGEST: usize = MOST / 2;

pub struct Flac {
    is_playing: bool, // what stands before the frames is behind
    is_open: bool,
    skip: usize,
    rate: u32,
    bits: u32,
    side: [[i32; LONGEST]; 2],
}

/// Why there is no frame: it is not all there, or it is none.
enum No {
    More,
    None,
}
type Got<T> = Result<T, No>;

struct Bits<'a> {
    data: &'a [u8],
    at: usize,
    held: u32, // bits still to give, at the top
    count: u32,
}

impl<'a> Bits<'a> {
    fn new(data: &'a [u8]) -> Self {
        Bits { data, at: 0, held: 0, count: 0 }
    }

    #[inline(always)]
    fn fill(&mut self) {
        while self.count <= 24 {
            let Some(&b) = self.data.get(self.at) else { return };
            self.held |= (b as u32) << (24 - self.count);
            self.at += 1;
            self.count += 8;
        }
    }

    /// Up to 24 at once.
    #[inline(always)]
    fn few(&mut self, n: u32) -> Got<u32> {
        if n == 0 {
            return Ok(0);
        }
        if self.count < n {
            self.fill();
            if self.count < n {
                return Err(No::More);
            }
        }
        let v = self.held >> (32 - n);
        self.held <<= n;
        self.count -= n;
        Ok(v)
    }

    fn get(&mut self, n: u32) -> Got<u32> {
        if n > 16 {
            return Ok(self.few(n - 16)? << 16 | self.few(16)?);
        }
        self.few(n)
    }

    fn signed(&mut self, n: u32) -> Got<i32> {
        if n == 0 {
            return Ok(0);
        }
        let v = self.get(n)?;
        Ok(((v << (32 - n)) as i32) >> (32 - n))
    }

    /// How many zeros stand before the next one, which is taken too.
    #[inline(always)]
    fn zeros(&mut self) -> Got<u32> {
        let mut n = 0;
        loop {
            if self.held != 0 {
                let z = self.held.leading_zeros();
                self.held = self.held << z << 1;
                self.count -= z + 1;
                return Ok(n + z);
            }
            n += self.count;
            self.count = 0;
            self.fill();
            if self.count == 0 {
                return Err(No::More);
            }
        }
    }

    /// Goes on with the next whole byte, and says which that is.
    fn align(&mut self) -> usize {
        self.held <<= self.count % 8;
        self.count -= self.count % 8;
        self.at - self.count as usize / 8
    }
}

fn crc(data: &[u8], shape: u32, bits: u32) -> u32 {
    let mut c = 0u32;
    for &b in data {
        c ^= (b as u32) << (bits - 8);
        for _ in 0..8 {
            c = if c >> (bits - 1) & 1 == 1 { c << 1 ^ shape } else { c << 1 };
        }
        c &= (1u32 << bits) - 1;
    }
    c
}

struct Head {
    length: usize,
    rate: u32,
    way: u32, // how the sides are written
    bits: u32,
}

fn head(b: &mut Bits, of: (u32, u32)) -> Got<Head> {
    if b.get(15)? != 0x7ffc {
        return Err(No::None);
    }
    b.get(1)?;
    let (long, fast, way, wide) = (b.get(4)?, b.get(4)?, b.get(4)?, b.get(3)?);
    if b.get(1)? != 0 || long == 0 || way > 10 || fast == 15 {
        return Err(No::None);
    }
    // Which frame it is, written as letters are in UTF-8.
    let first = b.get(8)? as u8;
    let more = first.leading_ones();
    if more == 1 || more == 8 {
        return Err(No::None);
    }
    for _ in 1..more {
        if b.get(8)? >> 6 != 2 {
            return Err(No::None);
        }
    }
    let length = match long {
        1 => 192,
        2..=5 => 576 << (long - 2),
        6 => b.get(8)? as usize + 1,
        7 => b.get(16)? as usize + 1,
        n => 256 << (n - 8),
    };
    let rate = match fast {
        0 => of.0,
        1..=11 => [88200, 176400, 192000, 8000, 16000, 22050, 24000, 32000, 44100, 48000, 96000][fast as usize - 1],
        12 => b.get(8)? * 1000,
        13 => b.get(16)?,
        _ => b.get(16)? * 10,
    };
    let bits = [of.1, 8, 12, 0, 16, 20, 24, 0][wide as usize];
    let end = b.align();
    if b.get(8)? != crc(&b.data[..end], 0x07, 8) || length > LONGEST || bits == 0 || rate == 0 {
        return Err(No::None);
    }
    Ok(Head { length, rate, way, bits })
}

/// What the guess missed, after the first `order` samples.
fn rest(b: &mut Bits, order: usize, out: &mut [i32]) -> Got<()> {
    let kind = b.get(2)?;
    if kind > 1 {
        return Err(No::None);
    }
    let (wide, plain) = if kind == 0 { (4, 15) } else { (5, 31) };
    let parts = b.get(4)?;
    let each = out.len() >> parts;
    if each << parts != out.len() || each < order {
        return Err(No::None);
    }
    for p in 0..1usize << parts {
        let part = &mut out[if p == 0 { order } else { p * each }..(p + 1) * each];
        let k = b.get(wide)?;
        if k == plain {
            let n = b.get(5)?;
            for v in part {
                *v = b.signed(n)?;
            }
        } else {
            for v in part {
                let high = b.zeros()?;
                let u = high << k | b.get(k)?;
                *v = (u >> 1) as i32 ^ -((u & 1) as i32);
            }
        }
    }
    Ok(())
}

fn side(b: &mut Bits, bits: u32, out: &mut [i32]) -> Got<()> {
    if b.get(1)? != 0 {
        return Err(No::None);
    }
    let kind = b.get(6)?;
    let wasted = if b.get(1)? == 1 { b.zeros()? + 1 } else { 0 };
    if wasted >= bits {
        return Err(No::None);
    }
    let bits = bits - wasted;
    let n = out.len();
    match kind {
        0 => {
            let v = b.signed(bits)?;
            out.fill(v);
        }
        1 => {
            for v in out.iter_mut() {
                *v = b.signed(bits)?;
            }
        }
        8..=12 => {
            let order = kind as usize - 8;
            if order > n {
                return Err(No::None);
            }
            for v in &mut out[..order] {
                *v = b.signed(bits)?;
            }
            rest(b, order, out)?;
            // Wrapping: a damaged frame may be anything, and is thrown away by its sum.
            for i in order..n {
                let back = |k: usize| out[i - k];
                let guess = match order {
                    0 => 0,
                    1 => back(1),
                    2 => back(1).wrapping_mul(2).wrapping_sub(back(2)),
                    3 => back(1).wrapping_sub(back(2)).wrapping_mul(3).wrapping_add(back(3)),
                    _ => back(1).wrapping_add(back(3)).wrapping_mul(4).wrapping_sub(back(2).wrapping_mul(6)).wrapping_sub(back(4)),
                };
                out[i] = out[i].wrapping_add(guess);
            }
        }
        32.. => {
            let order = kind as usize - 31;
            if order > n {
                return Err(No::None);
            }
            for v in &mut out[..order] {
                *v = b.signed(bits)?;
            }
            let fine = b.get(4)? + 1;
            let shift = b.signed(5)?;
            if fine == 16 || shift < 0 {
                return Err(No::None);
            }
            let mut by = [0i32; 32];
            for v in &mut by[..order] {
                *v = b.signed(fine)?;
            }
            rest(b, order, out)?;
            let by = &by[..order];
            // Sums that stay within 32 bits are much quicker on the small processors.
            let is_small = bits + fine + (32 - (order as u32).leading_zeros()) <= 32;
            for i in order..n {
                let (known, new) = out.split_at_mut(i);
                let near = known[i - order..].iter().rev();
                let guess = if is_small {
                    near.zip(by).fold(0i32, |s, (&v, &c)| s.wrapping_add(v.wrapping_mul(c))) >> shift
                } else {
                    (near.zip(by).fold(0i64, |s, (&v, &c)| s.wrapping_add(v as i64 * c as i64)) >> shift) as i32
                };
                new[0] = new[0].wrapping_add(guess);
            }
        }
        _ => return Err(No::None),
    }
    if wasted > 0 {
        for v in out.iter_mut() {
            *v <<= wasted;
        }
    }
    Ok(())
}

impl Flac {
    pub fn jump(&mut self) {
        self.is_playing |= self.rate != 0;
        self.skip = 0;
    }

    fn frame(&mut self, data: &[u8], out: &mut [i16]) -> Got<Piece> {
        let mut b = Bits::new(data);
        let h = head(&mut b, (self.rate, self.bits))?;
        let (one, two) = self.side.split_at_mut(1);
        let (one, two) = (&mut one[0][..h.length], &mut two[0][..h.length]);
        let extra = |s: u32| h.bits + matches!((h.way, s), (8, 1) | (9, 0) | (10, 1)) as u32;
        side(&mut b, extra(0), one)?;
        if h.way > 0 {
            side(&mut b, extra(1), two)?;
        }
        // The further ones are only gone over: into the second, whose sound is put out before.
        let shift = |v: i32| if h.bits > 16 { (v >> (h.bits - 16)) as i16 } else { (v << (16 - h.bits)) as i16 };
        for ((to, &a), &c) in out.chunks_exact_mut(2).zip(one.iter()).zip(two.iter()) {
            let (l, r) = match h.way {
                0 => (a, a),
                8 => (a, a.wrapping_sub(c)),
                9 => (a.wrapping_add(c), c),
                10 => {
                    let mid = a << 1 | (c & 1);
                    (mid.wrapping_add(c) >> 1, mid.wrapping_sub(c) >> 1)
                }
                _ => (a, c),
            };
            (to[0], to[1]) = (shift(l), shift(r));
        }
        if h.way < 8 {
            for _ in 2..=h.way {
                side(&mut b, h.bits, two)?;
            }
        }
        let end = b.align();
        if b.get(16)? != crc(&data[..end], 0x8005, 16) {
            return Err(No::None);
        }
        Ok(Piece { used: end + 2, frames: h.length, rate: h.rate })
    }

    /// One block of what stands before the frames.
    fn before(&mut self, data: &[u8]) -> Option<Piece> {
        if !self.is_open {
            let four = data.get(..4)?;
            self.is_open = true;
            self.is_playing = four != b"fLaC";
            return Some(Piece::skip(if self.is_playing { 1 } else { 4 }));
        }
        let h = data.get(..4)?;
        let size = (h[1] as usize) << 16 | (h[2] as usize) << 8 | h[3] as usize;
        if h[0] & 127 == 0 && size >= 18 {
            let i = data.get(4..22)?;
            self.rate = (i[10] as u32) << 12 | (i[11] as u32) << 4 | i[12] as u32 >> 4;
            self.bits = ((i[12] as u32 & 1) << 4 | i[13] as u32 >> 4) + 1;
        }
        self.is_playing = h[0] >> 7 == 1;
        self.skip = 4 + size;
        Some(self.pass(data))
    }

    fn pass(&mut self, data: &[u8]) -> Piece {
        let n = self.skip.min(data.len());
        self.skip -= n;
        Piece::skip(n)
    }

    pub fn next(&mut self, data: &[u8], ended: bool, out: &mut [i16]) -> Piece {
        if self.skip > 0 {
            return self.pass(data);
        }
        if !self.is_playing {
            return self.before(data).unwrap_or(Piece::skip(if ended { data.len() } else { 0 }));
        }
        // Whatever is no frame is passed over.
        let from = data.windows(2).position(|w| w[0] == 0xff && w[1] & 0xfe == 0xf8).unwrap_or(data.len().saturating_sub(!ended as usize));
        if from > 0 {
            return Piece::skip(from);
        }
        if data.len() < 2 {
            return Piece::skip(if ended { data.len() } else { 0 });
        }
        match self.frame(data, out) {
            Ok(p) => p,
            Err(No::More) if !ended && data.len() < FULL => Piece::default(),
            Err(_) => Piece::skip(1),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn play(flac: &[u8], step: usize, from: usize) -> (Vec<i16>, u32) {
        let mut f: Box<Flac> = unsafe { Box::new(core::mem::zeroed()) };
        let (mut have, mut all, mut rate, mut out) = (vec![], vec![], 0, [0i16; MOST]);
        if from > 0 {
            while !f.is_playing || f.skip > 0 {
                let p = f.next(&flac[have.len()..], false, &mut out);
                have.resize(have.len() + p.used, 0);
            }
            have.clear();
            f.jump();
        }
        let mut feed = flac[from..].chunks(step);
        loop {
            let more = feed.next();
            have.extend_from_slice(more.unwrap_or(&[]));
            loop {
                let p = f.next(&have, more.is_none(), &mut out);
                if p.used == 0 {
                    break;
                }
                have.drain(..p.used);
                if p.frames > 0 {
                    rate = p.rate;
                    all.extend_from_slice(&out[..p.frames * 2]);
                }
            }
            if more.is_none() {
                return (all, rate);
            }
        }
    }

    static TONE: &[u8] = include_bytes!("../../../tests/tone.flac"); // the same as tone.raw
    static RAW: &[u8] = include_bytes!("../../../tests/tone_flac.raw");
    fn raw() -> Vec<i16> {
        RAW.chunks_exact(2).map(|b| i16::from_le_bytes([b[0], b[1]])).collect()
    }

    #[test]
    fn every_sample_is_as_it_was() {
        for step in [777, 9999] {
            let (sound, rate) = play(TONE, step, 0);
            assert_eq!(rate, 44100);
            assert!(sound == raw());
        }
    }

    #[test]
    fn from_the_middle_it_finds_the_next_frame() {
        let (sound, _) = play(TONE, 5000, TONE.len() / 2);
        assert!(sound.len() > raw().len() / 4 && raw().ends_with(&sound));
    }

    #[test]
    fn damage_costs_only_where_it_is() {
        let mut bad = TONE.to_vec();
        let at = bad.len() / 2;
        bad[at..at + 40].fill(0x55);
        let lost = raw().len() - play(&bad, 4096, 0).0.len();
        assert!(lost > 0 && lost <= 4 * 4608, "{lost}");
        let noise: Vec<u8> = (0..60000u32).map(|i| (i.wrapping_mul(2654435761) >> 24) as u8).collect();
        assert!(play(&noise, 1000, 0).0.is_empty());
        for cut in [0, 3, 30, 60, 5000] {
            play(&TONE[..cut], 100, 0);
        }
    }
}
