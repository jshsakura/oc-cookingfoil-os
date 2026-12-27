//! Packs a game in blocks, on the device itself, so that any one block can be unpacked while the
//! game runs. A block is an LZMA stream (lzma.rs reads it) behind its property byte; PLAIN there
//! means the bytes follow as they are.
//!
//! The cheapest way through a block is found, not guessed: every place in it knows what the
//! cheapest road there costs. What a bit costs comes from packing the block once before.
use crate::lzma::*;
use core::cmp::min;

/// The largest block. Distances and places fit sixteen bits with room for the codes below.
pub const BLOCK_MAX: usize = 32 * 1024;
pub const PLAIN: u8 = 0xff;
const LONGEST: usize = 273;
/// A copy this long is taken without looking at what else could be done.
const ENOUGH: usize = 128;
/// How many earlier places are tried for a match.
const TRIES: usize = 96;
const HASH: usize = 4096;
const NONE: u16 = u16::MAX;
/// Kinds of step: 0..3 repeat one of the last four distances, REPS + d copies from d + 1 back.
const REPS: usize = 4;
const LETTER: u16 = u16::MAX;
/// Bits of the letter before that choose the chances of a letter.
const LCS: [u32; 2] = [0, 1];
/// Few enough to fit the chip's near memory while a game runs.
pub const CHANCES: usize = LIT + (0x300 << 1);

#[derive(Clone, Copy)]
#[repr(C)]
struct Place {
    cost: u32,
    /// The step that led here; after the way is known, the step that leads on.
    len: u16,
    kind: u16,
    rep: [u16; 4],
    state: u8,
}

/// All zeroes is a good one.
#[repr(C)]
pub struct Work {
    probs: [u16; CHANCES],
    best: [u16; CHANCES],
    places: [Place; BLOCK_MAX + 1],
    before: [u16; BLOCK_MAX],
    head: [u16; HASH],
    pairs: [u16; 65536 >> 4],
    /// The nearest distance for every length found at one place.
    near: [u16; LONGEST + 1],
    bits: [u16; 128],
    lens: [[u32; LONGEST + 1]; 2],
    slots: [[u32; 64]; 4],
    nears: [[u32; 128]; 4],
    aligns: [u32; 16],
}

struct Out<'a> {
    to: &'a mut [u8],
    /// Including what no longer fits.
    at: usize,
    low: u64,
    range: u32,
    held: u8,
    pending: usize,
    first: bool,
}

impl<'a> Out<'a> {
    fn new(to: &'a mut [u8]) -> Self {
        Out { to, at: 0, low: 0, range: u32::MAX, held: 0, pending: 0, first: true }
    }

    fn put(&mut self, v: u8) {
        // The first byte of every stream is a zero the reader knows of.
        if core::mem::replace(&mut self.first, false) {
            return;
        }
        if let Some(b) = self.to.get_mut(self.at) {
            *b = v;
        }
        self.at += 1;
    }

    fn shift(&mut self) {
        if self.low < 0xff00_0000 || self.low >> 32 != 0 {
            let carry = (self.low >> 32) as u8;
            self.put(self.held.wrapping_add(carry));
            for _ in 0..self.pending {
                self.put(0xffu8.wrapping_add(carry));
            }
            self.pending = 0;
            self.held = (self.low >> 24) as u8;
        } else {
            self.pending += 1;
        }
        self.low = (self.low & 0x00ff_ffff) << 8;
    }

    #[inline]
    fn bit(&mut self, p: &mut u16, bit: usize) {
        let bound = (self.range >> 11) * *p as u32;
        if bit == 0 {
            self.range = bound;
            *p += (2048 - *p) >> 5;
        } else {
            self.low += bound as u64;
            self.range -= bound;
            *p -= *p >> 5;
        }
        while self.range < 1 << 24 {
            self.range <<= 8;
            self.shift();
        }
    }

    fn tree(&mut self, p: &mut [u16], bits: u32, v: usize) {
        let mut m = 1;
        for i in (0..bits).rev() {
            let b = v >> i & 1;
            self.bit(&mut p[m], b);
            m = m << 1 | b;
        }
    }

    fn back_tree(&mut self, p: &mut [u16], bits: u32, v: usize) {
        let mut m = 1;
        for i in 0..bits {
            let b = v >> i & 1;
            self.bit(&mut p[m], b);
            m = m << 1 | b;
        }
    }

    fn plain(&mut self, bits: u32, v: usize) {
        for i in (0..bits).rev() {
            self.range >>= 1;
            if v >> i & 1 == 1 {
                self.low += self.range as u64;
            }
            while self.range < 1 << 24 {
                self.range <<= 8;
                self.shift();
            }
        }
    }

    fn length(&mut self, p: &mut [u16], len: usize) {
        let v = len - 2;
        if v < 8 {
            self.bit(&mut p[0], 0);
            self.tree(&mut p[2..10], 3, v);
        } else if v < 16 {
            self.bit(&mut p[0], 1);
            self.bit(&mut p[1], 0);
            self.tree(&mut p[130..138], 3, v - 8);
        } else {
            self.bit(&mut p[0], 1);
            self.bit(&mut p[1], 1);
            self.tree(&mut p[258..514], 8, v - 16);
        }
    }

    /// The reader takes what lies past the end for zeroes, so of all the numbers that would do
    /// the one with the most zeroes at its end is written, and those are left out.
    fn finish(mut self) -> usize {
        let top = self.low + self.range as u64 - 1;
        for zeroes in (0..=32).rev() {
            let v = top >> zeroes << zeroes;
            if v >= self.low {
                self.low = v;
                break;
            }
        }
        for _ in 0..5 {
            self.shift();
        }
        let mut n = self.at;
        while n > 0 && n <= self.to.len() && self.to[n - 1] == 0 {
            n -= 1;
        }
        n
    }
}

fn slot_of(d: usize) -> usize {
    if d < 4 {
        return d;
    }
    let top = usize::BITS as usize - 1 - d.leading_zeros() as usize;
    top << 1 | d >> (top - 1) & 1
}

fn after_letter(state: usize) -> usize {
    if state < 4 { 0 } else if state < 10 { state - 3 } else { state - 6 }
}

/// Where `from` and what lies `back` behind it stop being the same.
fn same(data: &[u8], from: usize, back: usize) -> usize {
    if back > from {
        return 0;
    }
    let most = min(data.len() - from, LONGEST);
    let (a, b) = (&data[from..from + most], &data[from - back..from - back + most]);
    a.iter().zip(b).position(|(x, y)| x != y).unwrap_or(most)
}

impl Work {
    #[inline(always)]
    fn price(&self, p: usize, bit: usize) -> u32 {
        let v = self.best[p] as usize;
        self.bits[(if bit == 0 { v } else { 2048 - v }) >> 4 & 127] as u32
    }

    fn tree_price(&self, p: usize, bits: u32, v: usize) -> u32 {
        let (mut m, mut sum) = (1, 0);
        for i in (0..bits).rev() {
            let b = v >> i & 1;
            sum += self.price(p + m, b);
            m = m << 1 | b;
        }
        sum
    }

    fn back_price(&self, p: usize, bits: u32, v: usize) -> u32 {
        let (mut m, mut sum) = (1, 0);
        for i in 0..bits {
            let b = v >> i & 1;
            sum += self.price(p + m, b);
            m = m << 1 | b;
        }
        sum
    }

    fn letter_price(&self, set: usize, v: usize, hint: Option<usize>) -> u32 {
        let (mut m, mut sum, mut hint) = (1usize, 0, hint);
        for i in (0..8).rev() {
            let b = v >> i & 1;
            sum += self.price(set + m + hint.map_or(0, |h| (1 + (h >> i & 1)) << 8), b);
            m = m << 1 | b;
            if hint.is_some_and(|h| h >> i & 1 != b) {
                hint = None;
            }
        }
        sum
    }

    /// Sixteenths of a bit, from the chances in `best`.
    fn learn_prices(&mut self) {
        for (i, out) in self.bits.iter_mut().enumerate() {
            // 11 less the logarithm of the middle of what falls here, by squaring.
            let (mut w, mut n) = (((i << 4) + 8) as u32, 0);
            for _ in 0..4 {
                w *= w;
                n <<= 1;
                while w >= 1 << 16 {
                    w >>= 1;
                    n += 1;
                }
            }
            *out = ((11 << 4) - 15 - n) as u16;
        }
        for (k, base) in [LEN, REP_LEN].into_iter().enumerate() {
            for len in 2..=LONGEST {
                let v = len - 2;
                self.lens[k][len] = if v < 8 {
                    self.price(base, 0) + self.tree_price(base + 2, 3, v)
                } else if v < 16 {
                    self.price(base, 1) + self.price(base + 1, 0) + self.tree_price(base + 130, 3, v - 8)
                } else {
                    self.price(base, 1) + self.price(base + 1, 1) + self.tree_price(base + 258, 8, v - 16)
                };
            }
        }
        for k in 0..4 {
            for slot in 0..32 {
                let plain = if slot >= 14 { ((slot >> 1) as u32 - 5) << 4 } else { 0 };
                self.slots[k][slot] = self.tree_price(SLOT + k * 64, 6, slot) + plain;
            }
            for d in 0..128 {
                let slot = slot_of(d);
                let mut v = self.slots[k][slot];
                if slot >= 4 {
                    let bits = (slot >> 1) as u32 - 1;
                    let far = (2 | slot & 1) << bits;
                    v += self.back_price(NEAR + far - slot, bits, d - far);
                }
                self.nears[k][d] = v;
            }
        }
        for v in 0..16 {
            self.aligns[v] = self.back_price(ALIGN, 4, v);
        }
    }

    #[inline]
    fn far_price(&self, d: usize, len: usize) -> u32 {
        let k = min(len - 2, 3);
        if d < 128 { self.nears[k][d] } else { self.slots[k][slot_of(d)] + self.aligns[d & 15] }
    }

    /// The nearest place to copy each length from, in `near`; returns the longest length.
    fn look(&mut self, data: &[u8], at: usize) -> usize {
        let left = data.len() - at;
        if left < 2 {
            return 0;
        }
        let pair = (data[at] as usize | (data[at + 1] as usize) << 8) * 0x9e5 >> 4 & (self.pairs.len() - 1);
        let mut longest = 1;
        let near = self.pairs[pair];
        if near != NONE {
            let back = at - near as usize;
            let n = same(data, at, back);
            while longest < n {
                longest += 1;
                self.near[longest] = back as u16 - 1;
            }
        }
        if left >= 3 {
            let mut next = self.head[hash(data, at)];
            for _ in 0..TRIES {
                if next == NONE || longest >= min(left, LONGEST) {
                    break;
                }
                let from = next as usize;
                // Only one that also has the next letter right can be longer.
                if data[from + longest] == data[at + longest] {
                    let n = same(data, at, at - from);
                    while longest < n {
                        longest += 1;
                        self.near[longest] = (at - from - 1) as u16;
                    }
                }
                next = self.before[from];
            }
        }
        if longest < 2 { 0 } else { longest }
    }

    fn remember(&mut self, data: &[u8], at: usize) {
        if at + 2 <= data.len() {
            let pair = (data[at] as usize | (data[at + 1] as usize) << 8) * 0x9e5 >> 4 & (self.pairs.len() - 1);
            self.pairs[pair] = at as u16;
        }
        if at + 3 <= data.len() {
            let h = hash(data, at);
            self.before[at] = self.head[h];
            self.head[h] = at as u16;
        }
    }

    #[inline(always)]
    fn reach(&mut self, to: usize, cost: u32, len: usize, kind: u16) {
        let p = &mut self.places[to];
        if cost < p.cost {
            *p = Place { cost, len: len as u16, kind, ..*p };
        }
    }

    /// Leaves the steps of the cheapest way in `places`, each where it begins.
    fn find(&mut self, data: &[u8], lc: u32) {
        let n = data.len();
        self.learn_prices();
        self.head.fill(NONE);
        self.pairs.fill(NONE);
        for p in &mut self.places[..=n] {
            p.cost = u32::MAX;
        }
        self.places[0] = Place { cost: 0, len: 0, kind: LETTER, rep: [0; 4], state: 0 };
        let mut at = 0;
        while at < n {
            if at > 0 {
                let here = self.places[at];
                let from = self.places[at - here.len as usize];
                let (state, mut rep) = (from.state as usize, from.rep);
                let state = if here.kind == LETTER {
                    after_letter(state)
                } else if (here.kind as usize) < REPS {
                    rep[..=here.kind as usize].rotate_right(1);
                    if here.len == 1 { if state < 7 { 9 } else { 11 } } else if state < 7 { 8 } else { 11 }
                } else {
                    rep = [here.kind - REPS as u16, rep[0], rep[1], rep[2]];
                    if state < 7 { 7 } else { 10 }
                };
                self.places[at] = Place { state: state as u8, rep, ..here };
            }
            let Place { cost, rep, state, .. } = self.places[at];
            let state = state as usize;
            let (is_match, back) = (MATCH + state * 16, rep[0] as usize + 1);
            let hint = if back <= at { Some(data[at - back] as usize) } else { None };

            let before = if at > 0 { data[at - 1] as usize } else { 0 };
            let set = LIT + 0x300 * (before >> (8 - lc));
            let letter = cost + self.price(is_match, 0) + self.letter_price(set, data[at] as usize, if state >= 7 { hint } else { None });
            self.reach(at + 1, letter, 1, LETTER);

            let copy = cost + self.price(is_match, 1);
            let again = copy + self.price(REP + state, 1);
            if hint == Some(data[at] as usize) {
                self.reach(at + 1, again + self.price(REP0 + state, 0) + self.price(REP0_LONG + state * 16, 0), 1, 0);
            }
            let mut long = (0, 0);
            for k in 0..REPS {
                let len = same(data, at, rep[k] as usize + 1);
                if len < 2 {
                    continue;
                }
                let which = match k {
                    0 => self.price(REP0 + state, 0) + self.price(REP0_LONG + state * 16, 1),
                    1 => self.price(REP0 + state, 1) + self.price(REP1 + state, 0),
                    _ => self.price(REP0 + state, 1) + self.price(REP1 + state, 1) + self.price(REP2 + state, k - 2),
                };
                if len > long.0 {
                    long = (len, k);
                }
                for l in if len >= ENOUGH { len..=len } else { 2..=len } {
                    self.reach(at + l, again + which + self.lens[1][l], l, k as u16);
                }
            }
            if long.0 < ENOUGH {
                let len = self.look(data, at);
                let fresh = copy + self.price(REP + state, 0);
                for l in if len >= ENOUGH { len..=len } else { 2..=len } {
                    let d = self.near[l] as usize;
                    self.reach(at + l, fresh + self.lens[0][l] + self.far_price(d, l), l, (d + REPS) as u16);
                }
                long = (len, 0);
            }
            let to = if long.0 >= ENOUGH { at + long.0 } else { at + 1 };
            for i in at..to {
                // Inside a long copy most places would only point at one another.
                if i < at + 16 || i + 16 > to {
                    self.remember(data, i);
                }
            }
            at = to;
        }
        let (mut at, mut on) = (n, (0, LETTER));
        loop {
            let p = &mut self.places[at];
            let came = core::mem::replace(&mut on, (p.len, p.kind));
            (p.len, p.kind) = came;
            if at == 0 {
                break;
            }
            at -= on.0 as usize;
        }
    }

    /// Writes the steps down. Returns the size, also when `out` is too small for it.
    fn write(&mut self, data: &[u8], lc: u32, out: &mut [u8]) -> usize {
        let p = &mut self.probs;
        p.fill(HALF);
        let mut o = Out::new(out);
        let (mut at, mut state, mut rep) = (0usize, 0usize, [0usize; 4]);
        while at < data.len() {
            let Place { len, kind, .. } = self.places[at];
            let (len, kind) = (len as usize, kind);
            if kind == LETTER {
                o.bit(&mut p[MATCH + state * 16], 0);
                let before = if at > 0 { data[at - 1] as usize } else { 0 };
                let set = LIT + 0x300 * (before >> (8 - lc));
                let v = data[at] as usize;
                let mut hint = if state >= 7 { Some(data[at - rep[0] - 1] as usize) } else { None };
                let mut m = 1;
                for i in (0..8).rev() {
                    let b = v >> i & 1;
                    o.bit(&mut p[set + m + hint.map_or(0, |h| (1 + (h >> i & 1)) << 8)], b);
                    m = m << 1 | b;
                    if hint.is_some_and(|h| h >> i & 1 != b) {
                        hint = None;
                    }
                }
                state = after_letter(state);
                at += 1;
                continue;
            }
            o.bit(&mut p[MATCH + state * 16], 1);
            let kind = kind as usize;
            if kind >= REPS {
                let d = kind - REPS;
                o.bit(&mut p[REP + state], 0);
                o.length(&mut p[LEN..LEN + LEN_SIZE], len);
                let slot = slot_of(d);
                o.tree(&mut p[SLOT + min(len - 2, 3) * 64..][..64], 6, slot);
                if slot >= 4 {
                    let bits = (slot >> 1) as u32 - 1;
                    let far = (2 | slot & 1) << bits;
                    if slot < 14 {
                        o.back_tree(&mut p[NEAR + far - slot..ALIGN], bits, d - far);
                    } else {
                        o.plain(bits - 4, (d - far) >> 4);
                        o.back_tree(&mut p[ALIGN..ALIGN + 16], 4, d & 15);
                    }
                }
                rep = [d, rep[0], rep[1], rep[2]];
                state = if state < 7 { 7 } else { 10 };
            } else {
                o.bit(&mut p[REP + state], 1);
                o.bit(&mut p[REP0 + state], (kind > 0) as usize);
                if kind == 0 {
                    o.bit(&mut p[REP0_LONG + state * 16], (len > 1) as usize);
                } else {
                    o.bit(&mut p[REP1 + state], (kind > 1) as usize);
                    if kind > 1 {
                        o.bit(&mut p[REP2 + state], kind - 2);
                    }
                }
                rep[..=kind].rotate_right(1);
                if len > 1 {
                    o.length(&mut p[REP_LEN..REP_LEN + LEN_SIZE], len);
                    state = if state < 7 { 8 } else { 11 };
                } else {
                    state = if state < 7 { 9 } else { 11 };
                }
            }
            at += len;
        }
        o.finish()
    }
}

fn hash(data: &[u8], at: usize) -> usize {
    let v = data[at] as u32 | (data[at + 1] as u32) << 8 | (data[at + 2] as u32) << 16;
    (v.wrapping_mul(0x9e37_79b1) >> 20) as usize & (HASH - 1)
}

/// Packs one block; `out` has room for one byte more than it. Returns the size it became.
pub fn pack(data: &[u8], out: &mut [u8], w: &mut Work) -> Option<usize> {
    let n = data.len();
    if n == 0 || n > BLOCK_MAX || out.len() < n + 1 {
        return None;
    }
    // Once as if every bit were a surprise, then knowing what this block is like.
    w.best.fill(HALF);
    w.find(data, 0);
    let (mut size, mut lc) = (usize::MAX, 0);
    for _ in 0..2 {
        for l in LCS {
            let s = w.write(data, l, &mut []);
            if s < size {
                (size, lc) = (s, l);
            }
        }
        w.write(data, lc, &mut []);
        w.best = w.probs;
        w.find(data, lc);
        size = usize::MAX;
    }
    for l in LCS {
        let s = w.write(data, l, &mut []);
        if s < size {
            (size, lc) = (s, l);
        }
    }
    if size < n {
        size = w.write(data, lc, &mut out[1..=n]);
        out[0] = lc as u8;
        return Some(size + 1);
    }
    out[0] = PLAIN;
    out[1..=n].copy_from_slice(data);
    Some(n + 1)
}

/// Fills `out` with one block.
pub fn unpack(data: &[u8], out: &mut [u8], probs: &mut [u16]) -> Option<()> {
    let (&props, data) = data.split_first()?;
    if props == PLAIN {
        out.copy_from_slice(data.get(..out.len()).filter(|_| data.len() == out.len())?);
        return Some(());
    }
    run::<CHANCES>(props, data, out, probs)
}

/// The room packing needs, in bytes.
#[no_mangle]
pub extern "C" fn foil_game_work() -> usize {
    core::mem::size_of::<Work>()
}

/// The room unpacking needs, in bytes.
#[no_mangle]
pub extern "C" fn foil_game_chances() -> usize {
    CHANCES * 2
}

/// The size the block became, 0 when it is no block.
///
/// # Safety
/// `data` must be readable for `n` bytes, `out` writable for `room`, and `work` for
/// foil_game_work() bytes, zeroed, on an address malloc() would give.
#[no_mangle]
pub unsafe extern "C" fn foil_game_pack(data: *const u8, n: usize, out: *mut u8, room: usize, work: *mut Work) -> usize {
    if data.is_null() || out.is_null() || work.is_null() {
        return 0;
    }
    pack(core::slice::from_raw_parts(data, n), core::slice::from_raw_parts_mut(out, room), &mut *work).unwrap_or(0)
}

/// # Safety
/// As foil_lzma_unpack(); `work` has foil_game_chances() bytes.
#[no_mangle]
pub unsafe extern "C" fn foil_game_unpack(data: *const u8, len: usize, out: *mut u8, n: usize, work: *mut u16) -> bool {
    if data.is_null() || out.is_null() || work.is_null() {
        return false;
    }
    let (data, work) = (core::slice::from_raw_parts(data, len), core::slice::from_raw_parts_mut(work, CHANCES));
    unpack(data, core::slice::from_raw_parts_mut(out, n), work).is_some()
}

#[cfg(test)]
mod tests {
    use super::*;

    fn work() -> Box<Work> {
        unsafe { Box::from_raw(std::alloc::alloc_zeroed(std::alloc::Layout::new::<Work>()) as *mut Work) }
    }

    fn there_and_back(data: &[u8], w: &mut Work) -> usize {
        let mut out = vec![0; data.len() + 1];
        let n = pack(data, &mut out, w).unwrap();
        let mut back = vec![0; data.len()];
        unpack(&out[..n], &mut back, &mut vec![0; CHANCES]).unwrap();
        assert!(back == data, "{} bytes", data.len());
        n
    }

    #[test]
    fn whatever_it_is_it_comes_back() {
        let (mut w, mut seed) = (work(), 5u32);
        for round in 0..400 {
            let mut next = || {
                seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
                (seed >> 9) as usize
            };
            let n = if round < 40 { round + 1 } else { 1 + next() % if round % 20 == 0 { BLOCK_MAX } else { 3000 } };
            let kinds = 1 + next() % if round % 3 == 0 { 256 } else { 6 };
            let mut data: Vec<u8> = Vec::new();
            while data.len() < n {
                if data.is_empty() || next() % 3 == 0 {
                    data.push((next() % kinds) as u8);
                } else {
                    let back = 1 + next() % data.len();
                    for _ in 0..next() % 400 {
                        data.push(data[data.len() - back]);
                    }
                }
            }
            data.truncate(n);
            there_and_back(&data, &mut w);
        }
        for v in [0, 255] {
            assert!(there_and_back(&vec![v; BLOCK_MAX], &mut w) < 200);
        }
    }

    #[test]
    fn noise_grows_by_one_byte() {
        let mut seed = 9u32;
        let data: Vec<u8> = (0..16384).map(|_| { seed = seed.wrapping_mul(1664525).wrapping_add(1013904223); (seed >> 24) as u8 }).collect();
        assert!(there_and_back(&data, &mut work()) <= 16385);
    }

    #[test]
    fn a_broken_block_ends() {
        let (mut w, mut seed) = (work(), 3u32);
        let data: Vec<u8> = (0..16384u32).map(|i| (i * i >> 7) as u8).collect();
        let mut out = vec![0; 16385];
        let n = pack(&data, &mut out, &mut w).unwrap();
        for _ in 0..2000 {
            let mut bad = out[..n].to_vec();
            seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
            bad[(seed >> 8) as usize % n] ^= (seed >> 3) as u8 | 1;
            let _ = unpack(&bad, &mut vec![0; 16384], &mut vec![0; CHANCES]);
        }
        assert!(unpack(&[], &mut [0; 4], &mut vec![0; CHANCES]).is_none());
        assert!(unpack(&[PLAIN, 1, 2], &mut [0; 4], &mut vec![0; CHANCES]).is_none());
    }

    /// FOIL_GAMES names a list of files; prints what each becomes.
    #[test]
    fn games_come_back() {
        let Ok(list) = std::env::var("FOIL_GAMES") else { return };
        let mut w = work();
        let (mut all, mut packed) = (0, 0);
        for name in std::fs::read_to_string(list).unwrap().lines() {
            let data = std::fs::read(name).unwrap();
            let block = if name.contains(".gb") { 16384 } else { BLOCK_MAX };
            let n: usize = data.chunks(block).map(|b| there_and_back(b, &mut w)).sum();
            (all, packed) = (all + data.len(), packed + n);
        }
        println!("{all} -> {packed}");
    }
}
