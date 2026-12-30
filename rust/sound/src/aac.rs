//! AAC, the plain kind (LC) that radio stations send, frame by frame as ADTS carries it. One or two sides. Of the kinds
//! that add their upper half apart (HE-AAC) that half stays silent.

use crate::aac_tables::*;
use crate::waves::*;
use crate::Piece;

const LONG_N: usize = 1024;
const SHORT_N: usize = 128;
const HEAD: usize = 7;
const FRAME: usize = 1024;
/// Bands of one side: 51 of a long window, or 15 for each of up to eight groups.
const BANDS_MAX: usize = 120;

const START: u8 = 1;
const EIGHT: u8 = 2;
const STOP: u8 = 3;

const NOISE: u8 = 13;
const AGAINST: u8 = 14;
const ALONG: u8 = 15;

/// All zeros is one that has heard nothing yet.
pub struct Aac {
    side: [Side; 2],
    /// Each window's second half, for the next one.
    rest: [[f32; LONG_N]; 2],
    shape_before: [u8; 2],
    time: [f32; 2 * LONG_N],
    mix: [(f32, f32); 512],
    alike: [bool; BANDS_MAX], // the two sides hold their sum and their difference
    seed: u32,
    is_on: bool, // a frame was good, so the next one is where this one ends
}

struct Side {
    lines: [f32; LONG_N],
    look: Look,
    book: [u8; BANDS_MAX],
    scale: [i16; BANDS_MAX],
    shaping: [Shaping; 8],
}

/// How the lines of a frame are laid out.
#[derive(Clone, Copy)]
struct Look {
    sequence: u8,
    shape: u8,
    bands: u8,
    groups: u8,
    windows: [u8; 8], // of each group
}

#[derive(Clone, Copy)]
struct Shaping {
    filters: u8,
    filter: [Filter; 3],
}
#[derive(Clone, Copy)]
struct Filter {
    bands: u8,
    order: u8,
    down: bool,
    bent: [f32; 12],
}

/// It is damaged, or of a kind that is not understood.
struct No;
type Got<T> = Result<T, No>;

struct Bits<'a> {
    data: &'a [u8],
    at: usize, // in bits
}

impl Bits<'_> {
    /// Up to 24. Past the end there are zeros, and `is_over`.
    #[inline]
    fn peek(&self, n: u32) -> u32 {
        let byte = self.at / 8;
        let word = match self.data.get(byte..byte + 4) {
            Some(b) => u32::from_be_bytes([b[0], b[1], b[2], b[3]]),
            None => (0..4).fold(0, |v, i| v << 8 | u32::from(self.data.get(byte + i).copied().unwrap_or(0))),
        };
        if n == 0 { 0 } else { word << (self.at % 8) >> (32 - n) }
    }
    #[inline]
    fn get(&mut self, n: u32) -> u32 {
        let v = self.peek(n);
        self.at += n as usize;
        v
    }
    fn is(&mut self) -> bool {
        self.get(1) != 0
    }
    fn is_over(&self) -> bool {
        self.at > self.data.len() * 8
    }
    /// The place of the next code in the order of its book.
    #[inline]
    fn code(&mut self, lengths: &[u8; 19]) -> usize {
        let ahead = self.peek(19);
        let (mut first, mut place) = (0u32, 0usize);
        for (i, &n) in lengths.iter().enumerate() {
            let code = ahead >> (18 - i);
            if code - first < u32::from(n) {
                self.at += i + 1;
                return place + (code - first) as usize;
            }
            place += n as usize;
            first = (first + u32::from(n)) << 1;
        }
        self.at = usize::MAX / 2; // every book is complete, so this is never reached
        0
    }
}

/// The smallest that has not to be right to the last bit.
fn root32(x: f32) -> f32 {
    let mut r = f32::from_bits((x.to_bits() >> 1) + 0x1fbd_1df5);
    for _ in 0..3 {
        r = (r + x / r) / 2.0;
    }
    r
}

/// 2 to the power of n/4.
fn quarters(n: i32) -> f32 {
    let whole = (n >> 2).clamp(-126, 127);
    f32::from_bits(((whole + 127) as u32) << 23) * QUARTER[(n & 3) as usize]
}

/// To the power of 4/3, with its sign. Beyond the table by way of an eighth, between two of its places.
#[inline]
fn raise(q: f32) -> f32 {
    let n = q.abs() as u32 as usize;
    let v = if n < 1024 {
        POWER[n]
    } else {
        let at = (n / 8).min(1024);
        (POWER[at] + (POWER[at + 1] - POWER[at]) * ((n % 8) as f32 / 8.0)) * 16.0
    };
    if q < 0.0 { -v } else { v }
}

impl Look {
    fn read(b: &mut Bits, most: (usize, usize)) -> Got<Look> {
        let mut l = Look { sequence: 0, shape: 0, bands: 0, groups: 1, windows: [1, 0, 0, 0, 0, 0, 0, 0] };
        b.get(1);
        l.sequence = b.get(2) as u8;
        l.shape = b.get(1) as u8;
        if l.sequence == EIGHT {
            l.bands = b.get(4) as u8;
            let with = b.get(7);
            for i in (0..7).rev() {
                if with >> i & 1 == 0 {
                    l.groups += 1;
                }
                l.windows[l.groups as usize - 1] += 1;
            }
        } else {
            l.bands = b.get(6) as u8;
            if b.is() {
                return Err(No); // it foretells from the frame before: not of the plain kind
            }
        }
        if l.bands as usize > if l.is_short() { most.1 } else { most.0 } { Err(No) } else { Ok(l) }
    }
    fn is_short(&self) -> bool {
        self.sequence == EIGHT
    }
}

impl Side {
    fn read(&mut self, b: &mut Bits, look: Option<Look>, rate: usize) -> Got<()> {
        let table = BANDS[rate];
        let gain = b.get(8) as i32;
        self.look = match look {
            Some(l) => l,
            None => Look::read(b, (table.0.len() - 1, table.1.len() - 1))?,
        };
        let bands = if self.look.is_short() { table.1 } else { table.0 };
        self.books(b)?;
        self.scales(b, gain)?;
        let is_pulsed = b.is();
        let mut pulse = [(0u32, 0u32); 4];
        let (mut pulses, mut from) = (0, 0);
        if is_pulsed {
            if self.look.is_short() {
                return Err(No);
            }
            pulses = b.get(2) as usize + 1;
            from = usize::from(*bands.get(b.get(6) as usize).ok_or(No)?);
            for p in &mut pulse[..pulses] {
                *p = (b.get(5), b.get(4));
            }
        }
        self.shaped(b)?;
        if b.is() {
            return Err(No); // a gain that changes within the frame: not of the plain kind
        }
        self.lines.fill(0.0);
        self.spectrum(b, bands)?;
        for &(ahead, by) in &pulse[..pulses] {
            from += ahead as usize;
            let line = self.lines.get_mut(from).ok_or(No)?;
            *line += if *line > 0.0 { by as f32 } else { -(by as f32) };
        }
        if b.is_over() { Err(No) } else { Ok(()) }
    }

    fn books(&mut self, b: &mut Bits) -> Got<()> {
        let bits = if self.look.is_short() { 3 } else { 5 };
        let bands = self.look.bands as usize;
        for g in 0..self.look.groups as usize {
            let mut at = 0;
            while at < bands {
                let book = b.get(4) as u8;
                let mut n = 0;
                loop {
                    let more = b.get(bits) as usize;
                    n += more;
                    if more != (1 << bits) - 1 {
                        break;
                    }
                }
                if book == 12 || n == 0 || at + n > bands || b.is_over() {
                    return Err(No);
                }
                self.book[g * bands + at..][..n].fill(book);
                at += n;
            }
        }
        Ok(())
    }

    fn scales(&mut self, b: &mut Bits, gain: i32) -> Got<()> {
        let (mut loud, mut aside, mut noise, mut is_first) = (gain, 0, gain - 90, true);
        for i in 0..self.look.groups as usize * self.look.bands as usize {
            let book = self.book[i];
            if book == 0 {
                self.scale[i] = 0;
                continue;
            }
            let by = if book == NOISE && is_first { b.get(9) as i32 - 256 } else { i32::from(SCALE.means[b.code(&SCALE.lengths)]) - 60 };
            let which = match book {
                NOISE => {
                    is_first = false;
                    &mut noise
                }
                AGAINST | ALONG => &mut aside,
                _ => &mut loud,
            };
            *which += by;
            if (book < NOISE && !(0..256).contains(which)) || !(-1000..1000).contains(which) {
                return Err(No);
            }
            self.scale[i] = *which as i16;
        }
        Ok(())
    }

    fn shaped(&mut self, b: &mut Bits) -> Got<()> {
        for s in &mut self.shaping {
            s.filters = 0;
        }
        if !b.is() {
            return Ok(());
        }
        let short = self.look.is_short();
        let (windows, count, length, order) = if short { (8, 1, 4, 3) } else { (1, 2, 6, 5) };
        for s in &mut self.shaping[..windows] {
            s.filters = b.get(count) as u8;
            if s.filters == 0 {
                continue;
            }
            let fine = b.get(1);
            for f in &mut s.filter[..s.filters as usize] {
                f.bands = b.get(length) as u8;
                f.order = b.get(order) as u8;
                if f.order > if short { 7 } else { 12 } {
                    return Err(No);
                }
                if f.order == 0 {
                    continue;
                }
                f.down = b.is();
                let less = b.get(1);
                let bits = 3 + fine - less;
                for k in &mut f.bent[..f.order as usize] {
                    let v = b.get(bits);
                    // The one bit that was left out is that of the sign.
                    let v = if less == 1 && v >> (bits - 1) == 1 { v + (1 << bits) } else { v };
                    *k = BENT[fine as usize][v as usize];
                }
            }
        }
        Ok(())
    }

    /// The numbers as they are written; their size comes later.
    fn spectrum(&mut self, b: &mut Bits, bands: &[u16]) -> Got<()> {
        let (all, mut from) = (self.look.bands as usize, 0);
        for g in 0..self.look.groups as usize {
            let windows = self.look.windows[g] as usize;
            for band in 0..all {
                let book = self.book[g * all + band];
                if book == 0 || book >= NOISE {
                    continue;
                }
                let (low, high) = (bands[band] as usize, bands[band + 1] as usize);
                for w in 0..windows {
                    let at = from + w * SHORT_N;
                    numbers(b, book, &mut self.lines[at + low..at + high])?;
                }
                if b.is_over() {
                    return Err(No);
                }
            }
            from += windows * SHORT_N;
        }
        Ok(())
    }

    /// Calls for every band and window: (number of the band, its book and scale, its lines).
    fn each(&mut self, bands: &[u16], mut call: impl FnMut(usize, u8, i32, &mut [f32])) {
        let (all, mut from) = (self.look.bands as usize, 0);
        for g in 0..self.look.groups as usize {
            for w in 0..self.look.windows[g] as usize {
                for band in 0..all {
                    let i = g * all + band;
                    let at = from + w * SHORT_N;
                    call(i, self.book[i], i32::from(self.scale[i]), &mut self.lines[at + bands[band] as usize..at + bands[band + 1] as usize]);
                }
            }
            from += self.look.windows[g] as usize * SHORT_N;
        }
    }

    fn size(&mut self, bands: &[u16], seed: &mut u32) {
        self.each(bands, |_, book, scale, lines| match book {
            0 | AGAINST | ALONG => {}
            NOISE => {
                let mut all = 0.0;
                for l in lines.iter_mut() {
                    *seed = seed.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
                    *l = (*seed as i32 >> 16) as f32;
                    all += *l * *l;
                }
                let by = if all > 0.0 { quarters(scale) / root32(all) } else { 0.0 };
                lines.iter_mut().for_each(|l| *l *= by);
            }
            _ => {
                let by = quarters(scale - 100);
                lines.iter_mut().for_each(|l| *l = raise(*l) * by);
            }
        });
    }

    fn shape(&mut self, rate: usize) {
        let short = self.look.is_short();
        let bands = if short { BANDS[rate].1 } else { BANDS[rate].0 };
        let most = usize::from(if short { SHAPED[rate].1 } else { SHAPED[rate].0 }).min(self.look.bands as usize);
        for (w, s) in self.shaping.iter().enumerate().take(if short { 8 } else { 1 }) {
            let mut top = bands.len() - 1;
            for f in &s.filter[..s.filters as usize] {
                let bottom = top.saturating_sub(f.bands as usize);
                let (low, high) = (bands[bottom.min(most)] as usize, bands[top.min(most)] as usize);
                top = bottom;
                if f.order > 0 && high > low {
                    undo(f, &mut self.lines[w * SHORT_N + low..w * SHORT_N + high]);
                }
            }
        }
    }
}

fn undo(f: &Filter, lines: &mut [f32]) {
    let order = f.order as usize;
    let mut a = [0.0f32; 12];
    for (m, &k) in f.bent[..order].iter().enumerate() {
        let before = a;
        for i in 0..m {
            a[i] = before[i] + k * before[m - 1 - i];
        }
        a[m] = k;
    }
    let n = lines.len();
    for i in 0..n {
        let mut v = 0.0;
        for (k, &by) in a[..order.min(i)].iter().enumerate() {
            v += by * if f.down { lines[n - i + k] } else { lines[i - 1 - k] };
        }
        lines[if f.down { n - 1 - i } else { i }] -= v;
    }
}

/// One band of one window, two or four numbers to a code.
fn numbers(b: &mut Bits, book: u8, lines: &mut [f32]) -> Got<()> {
    macro_rules! of {
        ($book:ident, $base:expr, $each:expr, $less:expr) => {
            for part in lines.chunks_exact_mut($each) {
                let mut v = $book.means[b.code(&$book.lengths)] as usize;
                let mut q = [0i32; 4];
                for i in (0..$each).rev() {
                    q[i] = (v % $base) as i32 - $less;
                    v /= $base;
                }
                if $less == 0 {
                    let mut signs = [false; 4];
                    for i in 0..$each {
                        signs[i] = q[i] != 0 && b.is();
                    }
                    for i in 0..$each {
                        if $base == 17 && q[i] == 16 {
                            let mut n = 4;
                            while b.is() {
                                n += 1;
                                if n > 12 {
                                    return Err(No);
                                }
                            }
                            q[i] = (1 << n) + b.get(n) as i32;
                        }
                        if signs[i] {
                            q[i] = -q[i];
                        }
                    }
                }
                for i in 0..$each {
                    part[i] = q[i] as f32;
                }
            }
        };
    }
    match book {
        1 => of!(BOOK_1, 3, 4, 1),
        2 => of!(BOOK_2, 3, 4, 1),
        3 => of!(BOOK_3, 3, 4, 0),
        4 => of!(BOOK_4, 3, 4, 0),
        5 => of!(BOOK_5, 9, 2, 4),
        6 => of!(BOOK_6, 9, 2, 4),
        7 => of!(BOOK_7, 8, 2, 0),
        8 => of!(BOOK_8, 8, 2, 0),
        9 => of!(BOOK_9, 13, 2, 0),
        10 => of!(BOOK_10, 13, 2, 0),
        11 => of!(BOOK_11, 17, 2, 0),
        _ => return Err(No),
    }
    Ok(())
}

/// The transform behind the other one, in place: 512 or 64 points.
fn around(z: &mut [(f32, f32)]) {
    let n = z.len();
    let shift = usize::BITS - n.trailing_zeros();
    for i in 0..n {
        let j = i.reverse_bits() >> shift;
        if i < j {
            z.swap(i, j);
        }
    }
    let mut half = 1;
    while half < n {
        let step = 256 / half;
        for block in z.chunks_exact_mut(2 * half) {
            let (low, high) = block.split_at_mut(half);
            for (k, (a, b)) in low.iter_mut().zip(high).enumerate() {
                let (c, s) = TURN[k * step];
                let t = (b.0 * c - b.1 * s, b.0 * s + b.1 * c);
                *b = (a.0 - t.0, a.1 - t.1);
                *a = (a.0 + t.0, a.1 + t.1);
            }
        }
        half *= 2;
    }
}

/// Lines to twice as many samples: 1024 to 2048, or 128 to 256.
fn to_time(lines: &[f32], z: &mut [(f32, f32)], twist: &[(f32, f32)], out: &mut [f32]) {
    let (half, fourth, eighth) = (lines.len(), lines.len() / 2, lines.len() / 4);
    for (k, (z, &(c, s))) in z.iter_mut().zip(twist).enumerate() {
        let (a, b) = (lines[2 * k], lines[half - 1 - 2 * k]);
        *z = (b * c - a * s, a * c + b * s);
    }
    around(z);
    for (z, &(c, s)) in z.iter_mut().zip(twist) {
        *z = (z.0 * c - z.1 * s, z.1 * c + z.0 * s);
    }
    for k in 0..eighth {
        out[2 * k] = z[eighth + k].1;
        out[2 * k + 1] = -z[eighth - 1 - k].0;
        out[fourth + 2 * k] = z[k].0;
        out[fourth + 2 * k + 1] = -z[fourth - 1 - k].1;
        out[half + 2 * k] = z[eighth + k].0;
        out[half + 2 * k + 1] = -z[eighth - 1 - k].1;
        out[half + fourth + 2 * k] = -z[k].1;
        out[half + fourth + 2 * k + 1] = z[fourth - 1 - k].0;
    }
}

impl Aac {
    /// The stream goes on elsewhere.
    pub fn jump(&mut self) {
        self.rest = [[0.0; LONG_N]; 2];
        self.is_on = false;
    }

    /// The next frame, as stereo.
    pub fn next(&mut self, data: &[u8], ended: bool, out: &mut [i16]) -> Piece {
        let is_head = |b: &[u8]| b[0] == 0xff && b[1] & 0xf6 == 0xf0;
        let Some(at) = data.windows(2).position(is_head) else {
            return Piece::skip(if ended { data.len() } else { data.len().saturating_sub(1) });
        };
        if at > 0 {
            self.is_on = false;
            return Piece::skip(at);
        }
        if data.len() < HEAD {
            return Piece::skip(if ended { data.len() } else { 0 });
        }
        let all = usize::from(data[3] & 3) << 11 | usize::from(data[4]) << 3 | usize::from(data[5]) >> 5;
        let (rate, before) = (usize::from(data[2] >> 2 & 15), if data[1] & 1 == 1 { HEAD } else { HEAD + 2 });
        if all <= before || rate >= RATES.len() {
            return Piece::skip(1);
        }
        // Anything may look like a head: until one frame was good, another one has to stand behind it.
        let needed = if self.is_on || ended { all } else { all + 2 };
        if data.len() < needed {
            return Piece::skip(if ended { data.len() } else { 0 });
        }
        if !self.is_on && data.len() >= all + 2 && !is_head(&data[all..]) {
            return Piece::skip(1);
        }
        self.is_on = true;
        match self.frame(&data[before..all], rate) {
            Ok(sides) => {
                for s in 0..sides {
                    self.sound(s, out);
                }
                if sides == 1 {
                    out[..2 * FRAME].chunks_exact_mut(2).for_each(|p| p[1] = p[0]);
                }
                Piece { used: all, frames: FRAME, rate: RATES[rate] }
            }
            Err(No) => {
                self.rest = [[0.0; LONG_N]; 2];
                Piece::skip(all)
            }
        }
    }

    /// Up to the lines of each side. How many there are.
    fn frame(&mut self, data: &[u8], rate: usize) -> Got<usize> {
        let mut b = Bits { data, at: 0 };
        while !b.is_over() {
            match b.get(3) {
                0 => {
                    b.get(4);
                    self.side[0].read(&mut b, None, rate)?;
                    let bands = self.bands(0, rate);
                    self.side[0].size(bands, &mut self.seed);
                    self.side[0].shape(rate);
                    return Ok(1);
                }
                1 => {
                    b.get(4);
                    self.pair(&mut b, rate)?;
                    return Ok(2);
                }
                // What is no sound may stand before it.
                4 => {
                    b.get(4);
                    let even = b.is();
                    let mut n = b.get(8) as usize;
                    if n == 255 {
                        n += b.get(8) as usize;
                    }
                    if even {
                        b.at = b.at.next_multiple_of(8);
                    }
                    b.at += n * 8;
                }
                6 => {
                    let mut n = b.get(4) as usize;
                    if n == 15 {
                        n = 14 + b.get(8) as usize;
                    }
                    b.at += n * 8;
                }
                _ => return Err(No),
            }
        }
        Err(No)
    }

    fn bands(&self, side: usize, rate: usize) -> &'static [u16] {
        if self.side[side].look.is_short() { BANDS[rate].1 } else { BANDS[rate].0 }
    }

    fn pair(&mut self, b: &mut Bits, rate: usize) -> Got<()> {
        let mut look = None;
        let mut mask = 0;
        self.alike.fill(false);
        if b.is() {
            let l = Look::read(b, (BANDS[rate].0.len() - 1, BANDS[rate].1.len() - 1))?;
            mask = b.get(2);
            for i in 0..l.groups as usize * l.bands as usize {
                self.alike[i] = match mask {
                    0 => false,
                    1 => b.is(),
                    2 => true,
                    _ => return Err(No),
                };
            }
            look = Some(l);
        }
        let [left, right] = &mut self.side;
        left.read(b, look, rate)?;
        right.read(b, look, rate)?;
        let of = |s: &Side| if s.look.is_short() { BANDS[rate].1 } else { BANDS[rate].0 };
        left.size(of(left), &mut self.seed);
        right.size(of(right), &mut self.seed);
        if look.is_some() {
            let bands = of(left);
            let (books, scales, alike) = (&left.book, &left.scale, &self.alike);
            let mut lines = &mut left.lines[..];
            let mut gone = 0;
            // The lines of the right side come in order within a window, so those of the left are cut off as they go.
            let base = right.lines.as_ptr() as usize;
            right.each(bands, |i, book, scale, r| {
                let at = (r.as_ptr() as usize - base) / core::mem::size_of::<f32>();
                let l = &mut core::mem::take(&mut lines)[at - gone..];
                let (l, after) = l.split_at_mut(r.len());
                gone = at + r.len();
                lines = after;
                match book {
                    ALONG | AGAINST => {
                        let turned = (book == AGAINST) != (mask == 1 && alike[i]);
                        let by = if turned { -quarters(-scale) } else { quarters(-scale) };
                        r.iter_mut().zip(l).for_each(|(r, l)| *r = *l * by);
                    }
                    NOISE if books[i] == NOISE && alike[i] => {
                        let by = quarters(scale - i32::from(scales[i]));
                        r.iter_mut().zip(l).for_each(|(r, l)| *r = *l * by);
                    }
                    _ if alike[i] && book < NOISE && books[i] < NOISE => r.iter_mut().zip(l).for_each(|(r, l)| (*l, *r) = (*l + *r, *l - *r)),
                    _ => {}
                }
            });
        }
        left.shape(rate);
        right.shape(rate);
        Ok(())
    }

    /// The lines of one side to its samples.
    fn sound(&mut self, side: usize, out: &mut [i16]) {
        let (s, rest, time) = (&self.side[side], &mut self.rest[side], &mut self.time);
        let (before, now) = (self.shape_before[side] as usize, s.look.shape as usize);
        const EDGE: usize = (LONG_N - SHORT_N) / 2;
        if s.look.is_short() {
            time.fill(0.0);
            for w in 0..8 {
                let mut part = [0.0f32; 2 * SHORT_N];
                to_time(&s.lines[w * SHORT_N..][..SHORT_N], &mut self.mix[..64], &TWIST_SHORT, &mut part);
                let (up, down) = (&SHORT[if w == 0 { before } else { now }], &SHORT[now]);
                let to = &mut time[EDGE + w * SHORT_N..][..2 * SHORT_N];
                for i in 0..SHORT_N {
                    to[i] += part[i] * up[i];
                    to[SHORT_N + i] += part[SHORT_N + i] * down[SHORT_N - 1 - i];
                }
            }
        } else {
            to_time(&s.lines, &mut self.mix, &TWIST_LONG, time);
            let (up, down) = time.split_at_mut(LONG_N);
            if s.look.sequence == STOP {
                up[..EDGE].fill(0.0);
                up[EDGE..EDGE + SHORT_N].iter_mut().zip(&SHORT[before]).for_each(|(t, w)| *t *= w);
            } else {
                up.iter_mut().zip(&LONG[before]).for_each(|(t, w)| *t *= w);
            }
            if s.look.sequence == START {
                down[EDGE..EDGE + SHORT_N].iter_mut().zip(SHORT[now].iter().rev()).for_each(|(t, w)| *t *= w);
                down[EDGE + SHORT_N..].fill(0.0);
            } else {
                down.iter_mut().zip(LONG[now].iter().rev()).for_each(|(t, w)| *t *= w);
            }
        }
        for i in 0..LONG_N {
            let v = time[i] + rest[i];
            out[i * 2 + side] = (v + if v < 0.0 { -0.5 } else { 0.5 }) as i16; // `as` keeps it inside
        }
        rest.copy_from_slice(&time[LONG_N..]);
        self.shape_before[side] = s.look.shape;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// 440 Hz left, 1250 Hz right with a click in every half second, 44.1 kHz, by ffmpeg.
    static TONE: &[u8] = include_bytes!("../../../tests/tone.aac");

    fn new() -> Box<Aac> {
        // As on the device: memory of zeros.
        unsafe { Box::<Aac>::new_zeroed().assume_init() }
    }

    fn play(aac: &[u8], step: usize) -> (Vec<i16>, u32) {
        let (mut d, mut have, mut all, mut rate) = (new(), Vec::new(), Vec::new(), 0);
        let mut out = vec![0i16; crate::MOST];
        let mut feed = aac.chunks(step);
        loop {
            let more = feed.next();
            have.extend_from_slice(more.unwrap_or(&[]));
            loop {
                let p = d.next(&have, more.is_none(), &mut out);
                have.drain(..p.used);
                if p.used == 0 {
                    break;
                }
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

    #[test]
    fn the_transform_is_the_one_of_the_book() {
        for n in [1024usize, 128] {
            let lines: Vec<f32> = (0..n).map(|i| ((i * 7919 + 13) % 2001) as f32 - 1000.0).collect();
            let mut out = vec![0.0; 2 * n];
            if n == 1024 { to_time(&lines, &mut [(0.0, 0.0); 512], &TWIST_LONG, &mut out) } else { to_time(&lines, &mut [(0.0, 0.0); 64], &TWIST_SHORT, &mut out) }
            for i in (0..2 * n).step_by(37) {
                let at = i as f64 + (n as f64 + 1.0) / 2.0;
                let is: f64 = lines.iter().enumerate().map(|(k, &x)| x as f64 * (std::f64::consts::PI / n as f64 * at * (k as f64 + 0.5)).cos()).sum::<f64>() / n as f64;
                assert!((is - out[i] as f64).abs() < 0.02, "{n} {i} {is} {}", out[i]);
            }
        }
    }

    #[test]
    fn each_side_has_its_own_pitch() {
        let (sound, rate) = play(TONE, 1460);
        assert_eq!(rate, 44100);
        let pitch = |side: usize| {
            let one: Vec<i16> = sound.iter().skip(side).step_by(2).skip(4410).take(44100).copied().collect();
            one.windows(2).filter(|w| w[0] < 0 && w[1] >= 0).count()
        };
        assert!(pitch(0).abs_diff(440) <= 3 && pitch(1).abs_diff(1250) <= 8, "{} {}", pitch(0), pitch(1));
    }

    #[test]
    fn how_it_arrives_does_not_change_the_sound() {
        assert_eq!(play(TONE, 211).0, play(TONE, 9999).0);
    }

    #[test]
    fn damage_does_no_harm() {
        let mut seed = 7u32;
        for _ in 0..300 {
            let mut bad = TONE[..9000].to_vec();
            for _ in 0..40 {
                seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
                let n = bad.len();
                bad[(seed >> 8) as usize % n] = seed as u8;
            }
            play(&bad, 4000);
        }
        let noise: Vec<u8> = (0..60000u32).map(|i| (i.wrapping_mul(2654435761) >> 24) as u8).collect();
        play(&noise, 1000);
        assert!(play(&[], 10).0.is_empty());
    }

    /// AAC_IN=file AAC_OUT=file cargo test --release -- --ignored to_file
    #[test]
    #[ignore]
    fn to_file() {
        let data = std::fs::read(std::env::var("AAC_IN").unwrap()).unwrap();
        let (sound, _) = play(&data, 1 << 16);
        std::fs::write(std::env::var("AAC_OUT").unwrap(), sound.iter().flat_map(|s| s.to_le_bytes()).collect::<Vec<u8>>()).unwrap();
    }
}
