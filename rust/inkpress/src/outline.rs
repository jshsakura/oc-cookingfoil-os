//! A typeface of many thousand letters, each packed by itself and drawn at any size.
//!
//! A letter is lines and curves on a coarse grid. What comes next is told by a range coder in
//! single bits, and how likely each bit is depends on what came before it. Those chances are
//! learnt once from the whole typeface (`press`) and carried along, so a letter costs some
//! fifty bytes and needs nothing but itself.
//!
//! The file: "INK1", u16 grid, u16 letters, u32 runs, then the chances, CHANCES bytes; per run
//! of letters that follow each other u32 first code, u16 count, u16 letters before it; per STEP
//! letters u32 where they begin; per letter u8 size in bytes and two bits for 256 and
//! 512 more; the letters.
//! Little endian.
//!
//! Drawing follows font-rs (Raph Levien, Apache 2.0) and ab_glyph_rasterizer: every edge adds
//! what it covers to a buffer, and one sum over it gives the shades.

pub const STEP: usize = 32;
const HEAD: usize = 12;

/// What the coder is asked for and what it is told: the packer knows the bit, the reader finds it.
pub trait Bits {
    fn bit(&mut self, chance: usize, known: bool) -> bool;
}

#[derive(Clone, Copy, PartialEq, Debug, Default)]
pub struct Piece {
    pub kind: u8,
    /// Steps from the last point: one for a line, two for a curve with one handle, three for one with two.
    pub d: [[i16; 2]; 3],
}
pub const END: u8 = 0;
pub const ACROSS: u8 = 1;
pub const DOWN: u8 = 2;
pub const LINE: u8 = 3;
pub const CURVE: u8 = 4;
pub const BEND: u8 = 5;

// Where each group of chances begins.
const NODES: usize = 16 + 32 + 3 * 16; // of one number
const WORDS: usize = 8; // how its neighbour was in size, in bits
const KIND: usize = 0; // 6 x 6 x 4 x 8
const SAME: usize = KIND + 6 * 6 * 4 * 8; // 2 x 6
const NUM: usize = SAME + 2 * 6;
const SLOTS: usize = 4 + 2 * 6 + 2 + 6 * 3 + 6 * 2; // contours, width, start x and y; straight by axis and what came before; slanted; curve; bend
const SIGN: usize = NUM + SLOTS * WORDS * NODES;
pub const CHANCES: usize = SIGN + SLOTS * 9;

struct Coder<'b, B: Bits> {
    bits: &'b mut B,
}

fn size_of(v: u32) -> usize {
    (32 - v.leading_zeros()) as usize
}

impl<B: Bits> Coder<'_, B> {
    fn tree(&mut self, at: usize, bits: u32, v: usize) -> usize {
        let mut m = 1;
        for i in (0..bits).rev() {
            m = m << 1 | self.bits.bit(at + m, v >> i & 1 == 1) as usize;
        }
        m - (1 << bits)
    }

    /// `after` is how many bits a number that goes with this one had.
    fn number(&mut self, slot: usize, after: usize, v: u32) -> u32 {
        let at = NUM + (slot * WORDS + after.min(WORDS - 1)) * NODES;
        let size = self.tree(at, 4, size_of(v));
        if size < 2 {
            return size as u32;
        }
        let rest = size as u32 - 1;
        let low = (v as usize) & ((1 << rest) - 1);
        let low = if size <= 5 {
            // Sizes 2 to 5 have 2, 4, 8 and 16 leaves, all in one set of 32.
            self.tree(at + 16 + (1 << rest) - 2, rest, low)
        } else {
            // The first three bits are told apart; what is below them is close to even.
            let more = rest - 3;
            let top = self.tree(at + 48 + (size.min(8) - 6) * 16, 3, low >> more);
            let mut v = top;
            for i in (0..more).rev() {
                v = v << 1 | self.bits.bit(at + 48 + (size.min(8) - 6) * 16 + 8 + (i as usize).min(7), low >> i & 1 == 1) as usize;
            }
            v
        };
        1 << rest | low as u32
    }

    /// `toward`: 0 to 8, what is known about which way it goes.
    fn signed(&mut self, slot: usize, after: usize, toward: usize, v: i16) -> i16 {
        let n = self.number(slot, after, v.unsigned_abs() as u32) as i16;
        if n != 0 && self.bits.bit(SIGN + slot * 9 + toward, v < 0) {
            -n
        } else {
            n
        }
    }
}

fn way(v: i16) -> usize {
    (v.signum() + 1) as usize
}

/// What a letter is besides its pieces.
#[derive(Clone, Copy, PartialEq, Debug, Default)]
pub struct Head {
    pub contours: u16,
    pub width: u16,
}

/// Goes over a letter in the one order both halves share. `start` and `piece` are given what was
/// read (or what they are to be) and hand back what it is: the packer's know it, the reader's
/// only look. None when it makes no sense.
pub fn letter<B: Bits>(
    bits: &mut B,
    grid: u16,
    head: Head,
    mut start: impl FnMut(Option<[i16; 2]>) -> [i16; 2],
    mut piece: impl FnMut(Option<Piece>) -> Piece,
) -> Option<Head> {
    let mut c = Coder { bits };
    let contours = c.number(0, 0, head.contours as u32) as u16;
    // Nearly every letter is a full em wide, or half of it.
    let short = c.signed(1, 0, 0, grid as i16 - head.width as i16);
    let head = Head { contours, width: (grid as i16).checked_sub(short)? as u16 };
    let mut from = [0i16; 2];
    for _ in 0..contours {
        let s = start(None);
        let x = c.signed(2, 0, 0, s[0].wrapping_sub(from[0]));
        let y = c.signed(3, size_of(x.unsigned_abs() as u32), way(x), s[1].wrapping_sub(from[1]));
        from = [from[0].checked_add(x)?, from[1].checked_add(y)?];
        start(Some(from));
        let (mut k1, mut k2) = (0usize, 0usize);
        let mut last = [0i16; 2]; // the last straight step, by axis
        let mut lately = [0i16; 2]; // the last step of any kind
        let mut n = 0usize;
        loop {
            let p = piece(None);
            let kind = c.tree(KIND + ((k1 * 6 + k2) * 4 + n.min(3)) * 8, 3, p.kind as usize) as u8;
            let mut out = Piece { kind, d: [[0; 2]; 3] };
            match kind {
                END => {}
                ACROSS | DOWN => {
                    let a = (kind == DOWN) as usize;
                    // The far side of a stroke is as long as the near one.
                    let back = last[a] != 0 && c.bits.bit(SAME + a * 6 + k1, p.d[0][a] == -last[a]);
                    let v = if back {
                        -last[a]
                    } else {
                        c.signed(4 + a * 6 + k1, size_of(last[a].unsigned_abs() as u32), way(last[a]) * 3 + way(lately[1 - a]), p.d[0][a])
                    };
                    out.d[0][a] = v;
                    last[a] = v;
                    lately = out.d[0];
                }
                LINE => {
                    let x = c.signed(16, size_of(lately[0].unsigned_abs() as u32), way(lately[0]) * 3 + way(lately[1]), p.d[0][0]);
                    let y = c.signed(17, size_of(x.unsigned_abs() as u32), way(x) * 3 + way(lately[1]), p.d[0][1]);
                    out.d[0] = [x, y];
                    lately = out.d[0];
                }
                CURVE | BEND => {
                    let (steps, first) = if kind == CURVE { (3, 18) } else { (2, 36) };
                    for i in 0..steps {
                        // A curve goes on the way the last step went.
                        let slot = first + i * 6;
                        let flat = (lately[0] == 0) as usize + 2 * (lately[1] == 0) as usize;
                        let flat = if flat == 3 { 0 } else { flat };
                        let x = c.signed(slot + flat, size_of(lately[0].unsigned_abs() as u32), way(lately[0]) * 3 + way(lately[1]), p.d[i][0]);
                        let y = c.signed(slot + 3 + (x == 0) as usize + (x == 0 && lately[0] == 0) as usize, size_of(lately[1].unsigned_abs() as u32), way(lately[1]) * 3 + way(x), p.d[i][1]);
                        out.d[i] = [x, y];
                        if out.d[i] != [0, 0] {
                            lately = out.d[i];
                        }
                    }
                }
                _ => return None,
            }
            if piece(Some(out)).kind == END {
                break;
            }
            (k2, k1) = (k1, kind as usize);
            n += 1;
            if n > 4000 {
                return None;
            }
        }
    }
    Some(head)
}

/// Reads bits of the chances a typeface carries, one byte each: how likely a 0 is, in 256ths.
struct Reader<'a> {
    chances: &'a [u8],
    data: &'a [u8],
    at: usize,
    range: u32,
    code: u32,
}

impl<'a> Reader<'a> {
    fn new(chances: &'a [u8], data: &'a [u8]) -> Self {
        let mut r = Reader { chances, data, at: 0, range: u32::MAX, code: 0 };
        for _ in 0..4 {
            r.code = r.code << 8 | r.next();
        }
        r
    }

    fn next(&mut self) -> u32 {
        let v = self.data.get(self.at).copied().unwrap_or(0);
        self.at += 1;
        v as u32
    }
}

/// From a byte to 4096ths; never quite sure of anything.
pub fn chance(b: u8) -> u32 {
    (b as u32 * 16 + 8).clamp(6, 4090)
}

impl Bits for Reader<'_> {
    fn bit(&mut self, at: usize, _: bool) -> bool {
        let bound = (self.range >> 12) * chance(self.chances.get(at).copied().unwrap_or(128));
        let one = self.code >= bound;
        if one {
            self.code -= bound;
            self.range -= bound;
        } else {
            self.range = bound;
        }
        while self.range < 1 << 24 {
            self.range <<= 8;
            self.code = self.code << 8 | self.next();
        }
        one
    }
}

pub struct Face<'a> {
    pub grid: u16,
    chances: &'a [u8],
    runs: &'a [u8],
    places: &'a [u8],
    sizes: &'a [u8],
    more: &'a [u8],
    body: &'a [u8],
    /// Where in the letters `body` begins: not at the first when only one of them was brought.
    begins: usize,
}

fn u16_at(d: &[u8], at: usize) -> Option<usize> {
    Some(u16::from_le_bytes(d.get(at..at + 2)?.try_into().ok()?) as usize)
}
fn u32_at(d: &[u8], at: usize) -> Option<usize> {
    Some(u32::from_le_bytes(d.get(at..at + 4)?.try_into().ok()?) as usize)
}

impl<'a> Face<'a> {
    /// How much lies before the letters themselves, told by the first HEAD bytes. All that is looked through is in it.
    pub fn table(d: &[u8]) -> Option<usize> {
        if d.get(..4)? != b"INK1" {
            return None;
        }
        let (letters, runs) = (u16_at(d, 6)?, u32_at(d, 8)?);
        (HEAD + CHANCES + letters.div_ceil(STEP) * 4 + letters + letters.div_ceil(4)).checked_add(runs.checked_mul(8)?)
    }

    /// With the one letter `code` and no other, `ink` being what place() says of it.
    pub fn with(table: &'a [u8], code: u32, ink: &'a [u8]) -> Option<Self> {
        let mut face = Self::new(table)?;
        let (from, size) = face.place(face.find(code)?)?;
        if ink.len() != size {
            return None;
        }
        face.body = ink;
        face.begins = from;
        Some(face)
    }

    pub fn new(d: &'a [u8]) -> Option<Self> {
        if d.get(..4)? != b"INK1" {
            return None;
        }
        let (grid, letters, runs) = (u16_at(d, 4)?, u16_at(d, 6)?, u32_at(d, 8)?);
        let (chances, d) = d.get(HEAD..)?.split_at_checked(CHANCES)?;
        let (runs, d) = d.split_at_checked(runs.checked_mul(8)?)?;
        let (places, d) = d.split_at_checked(letters.div_ceil(STEP) * 4)?;
        let (sizes, d) = d.split_at_checked(letters)?;
        let (more, body) = d.split_at_checked(letters.div_ceil(4))?;
        Some(Face { grid: grid as u16, chances, runs, places, sizes, more, body, begins: 0 })
    }

    /// The number of a letter in the file.
    pub fn find(&self, code: u32) -> Option<usize> {
        let (mut low, mut high) = (0, self.runs.len() / 8);
        while low < high {
            let mid = (low + high) / 2;
            let first = u32_at(self.runs, mid * 8)? as u32;
            if code < first {
                high = mid;
            } else if code - first >= u16_at(self.runs, mid * 8 + 4)? as u32 {
                low = mid + 1;
            } else {
                return Some(u16_at(self.runs, mid * 8 + 6)? + (code - first) as usize);
            }
        }
        None
    }

    fn size(&self, n: usize) -> Option<usize> {
        Some(*self.sizes.get(n)? as usize | (self.more.get(n / 4)? >> (n % 4 * 2) & 3) as usize * 256)
    }

    /// Where among the letters it begins, and how long it is.
    pub fn place(&self, n: usize) -> Option<(usize, usize)> {
        let mut from = u32_at(self.places, n / STEP * 4)?;
        for i in n / STEP * STEP..n {
            from += self.size(i)?;
        }
        Some((from, self.size(n)?))
    }

    /// Follows the outline of a letter, `edge` getting its lines and curves from point to point.
    pub fn follow(&self, n: usize, mut edge: impl FnMut([i16; 2], &Piece)) -> Option<Head> {
        let (from, size) = self.place(n)?;
        let from = from.checked_sub(self.begins)?;
        let data = self.body.get(from..from + size)?;
        let now = core::cell::Cell::new([0i16; 2]);
        let begin = core::cell::Cell::new([0i16; 2]);
        letter(
            &mut Reader::new(self.chances, data),
            self.grid,
            Head::default(),
            |s| {
                if let Some(s) = s {
                    now.set(s);
                    begin.set(s);
                }
                [0; 2]
            },
            |p| {
                let Some(p) = p else { return Piece::default() };
                let a = now.get();
                if p.kind == END {
                    let b = begin.get();
                    edge(a, &Piece { kind: LINE, d: [[b[0].wrapping_sub(a[0]), b[1].wrapping_sub(a[1])], [0; 2], [0; 2]] });
                } else {
                    edge(a, &p);
                    now.set(p.d.iter().fold(a, |a, d| [a[0].wrapping_add(d[0]), a[1].wrapping_add(d[1])]));
                }
                p
            },
        )
    }
}

/// Where the ink of a letter is, in dots, y upwards from the line it stands on.
#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Place {
    /// In 16ths of a dot.
    pub width: i32,
    pub x: i32,
    pub y: i32,
    pub w: i32,
    pub h: i32,
}

pub fn measure(face: &Face, code: u32, size: f32) -> Option<Place> {
    let scale = size / face.grid as f32;
    let (mut low, mut high) = ([i16::MAX; 2], [i16::MIN; 2]);
    let head = face.follow(face.find(code)?, |a, p| {
        // The handles of a curve hold it in.
        let mut at = a;
        let mut hold = |q: [i16; 2]| {
            for i in 0..2 {
                low[i] = low[i].min(q[i]);
                high[i] = high[i].max(q[i]);
            }
        };
        hold(at);
        for d in &p.d {
            at = [at[0].wrapping_add(d[0]), at[1].wrapping_add(d[1])];
            hold(at);
        }
    })?;
    let mut out = Place { width: (head.width as f32 * scale * 16.0 + 0.5) as i32, ..Place::default() };
    if head.contours > 0 {
        let floor = |v: i16| {
            let v = v as f32 * scale;
            let n = v as i32;
            if (n as f32) > v { n - 1 } else { n }
        };
        (out.x, out.y) = (floor(low[0]), floor(low[1]));
        (out.w, out.h) = (floor(high[0]) + 1 - out.x, floor(high[1]) + 1 - out.y);
    }
    Some(out)
}

struct Canvas<'a> {
    sum: &'a mut [f32],
    w: usize,
    h: usize,
}

impl Canvas<'_> {
    fn line(&mut self, a: [f32; 2], b: [f32; 2]) {
        if a[1] == b[1] {
            return;
        }
        let (dir, a, b) = if a[1] < b[1] { (1.0, a, b) } else { (-1.0, b, a) };
        let slope = (b[0] - a[0]) / (b[1] - a[1]);
        let mut x = a[0];
        if a[1] < 0.0 {
            x -= a[1] * slope;
        }
        let first = if a[1] > 0.0 { a[1] as usize } else { 0 };
        let last = self.h.min(if b[1] > 0.0 { b[1] as usize + 1 } else { 0 });
        for y in first..last {
            let row = y * self.w;
            let dy = ((y + 1) as f32).min(b[1]) - (y as f32).max(a[1]);
            if dy <= 0.0 {
                continue;
            }
            let next = x + slope * dy;
            let d = dy * dir;
            let (x0, x1) = if x < next { (x, next) } else { (next, x) };
            let x0 = x0.clamp(0.0, (self.w - 1) as f32);
            let x1 = x1.clamp(0.0, (self.w - 1) as f32);
            let i0 = x0 as usize;
            let i1 = x1 as usize + (x1 > x1 as usize as f32) as usize;
            if i1 <= i0 + 1 {
                let mid = 0.5 * (x0 + x1) - i0 as f32;
                self.sum[row + i0] += d - d * mid;
                self.sum[row + i0 + 1] += d * mid;
            } else {
                let s = 1.0 / (x1 - x0);
                let f0 = x0 - i0 as f32;
                let a0 = 0.5 * s * (1.0 - f0) * (1.0 - f0);
                let f1 = x1 - i1 as f32 + 1.0;
                let am = 0.5 * s * f1 * f1;
                self.sum[row + i0] += d * a0;
                if i1 == i0 + 2 {
                    self.sum[row + i0 + 1] += d * (1.0 - a0 - am);
                } else {
                    let a1 = s * (1.5 - f0);
                    self.sum[row + i0 + 1] += d * (a1 - a0);
                    for v in &mut self.sum[row + i0 + 2..row + i1 - 1] {
                        *v += d * s;
                    }
                    let a2 = a1 + (i1 - i0 - 3) as f32 * s;
                    self.sum[row + i1 - 1] += d * (1.0 - a2 - am);
                }
                self.sum[row + i1] += d * am;
            }
            x = next;
        }
    }
}

/// The room draw() needs, in f32.
pub fn room(p: &Place) -> usize {
    ((p.w + 2) * p.h) as usize + 1
}

/// Draws a letter where measure() said its ink is: one byte a dot, the top row first.
pub fn draw(face: &Face, code: u32, size: f32, p: &Place, out: &mut [u8], stride: usize, sum: &mut [f32]) -> Option<()> {
    if p.w <= 0 || p.h <= 0 || p.w > 1024 || p.h > 1024 || stride < p.w as usize {
        return None;
    }
    let (w, h) = (p.w as usize, p.h as usize);
    let sum = sum.get_mut(..room(p))?;
    if out.len() < stride * (h - 1) + w {
        return None;
    }
    sum.fill(0.0);
    let scale = size / face.grid as f32;
    // Two dots wider than the letter, so that an edge on the rim has a neighbour to share with.
    let mut c = Canvas { sum, w: w + 2, h };
    let put = |q: [i16; 2]| [q[0] as f32 * scale - p.x as f32, (p.y + p.h) as f32 - q[1] as f32 * scale];
    face.follow(face.find(code)?, |a, piece| {
        let mut at = a;
        let q = piece.d.map(|d| {
            at = [at[0].wrapping_add(d[0]), at[1].wrapping_add(d[1])];
            put(at)
        });
        let p0 = put(a);
        if piece.kind != CURVE && piece.kind != BEND {
            return c.line(p0, q[0]);
        }
        // One handle is the same curve with two of them two thirds of the way to it.
        let q = if piece.kind == CURVE {
            q
        } else {
            let to = |a: [f32; 2]| [a[0] + (q[0][0] - a[0]) * (2.0 / 3.0), a[1] + (q[0][1] - a[1]) * (2.0 / 3.0)];
            [to(p0), to(q[1]), q[1]]
        };
        // How far the curve strays from a line decides how many it is made of.
        let stray = |i: usize, a: [f32; 2], b: [f32; 2], c: [f32; 2]| {
            let v = a[i] - 2.0 * b[i] + c[i];
            if v < 0.0 { -v } else { v }
        };
        let far = (stray(0, p0, q[0], q[1]) + stray(1, p0, q[0], q[1])).max(stray(0, q[0], q[1], q[2]) + stray(1, q[0], q[1], q[2]));
        let n = [1, 2, 3, 4, 5, 6, 8, 10, 12][((far * 2.0) as usize).min(8)];
        let mut from = p0;
        for i in 1..=n {
            let t = i as f32 / n as f32;
            let u = 1.0 - t;
            let (a, b, c3, d) = (u * u * u, 3.0 * u * u * t, 3.0 * u * t * t, t * t * t);
            let to = [a * p0[0] + b * q[0][0] + c3 * q[1][0] + d * q[2][0], a * p0[1] + b * q[0][1] + c3 * q[1][1] + d * q[2][1]];
            c.line(from, to);
            from = to;
        }
    })?;
    for y in 0..h {
        let mut all = 0.0f32;
        for x in 0..w {
            all += c.sum[y * (w + 2) + x];
            let v = if all < 0.0 { -all } else { all };
            out[y * stride + x] = (v.min(1.0) * 255.0 + 0.5) as u8;
        }
    }
    Some(())
}

/// What the rest here calls the table: how much of the file it is, 0 for no such file.
///
/// # Safety
/// `first` must be readable for 12 bytes.
#[no_mangle]
pub unsafe extern "C" fn foil_outline_table(first: *const u8) -> usize {
    if first.is_null() {
        return 0;
    }
    Face::table(core::slice::from_raw_parts(first, HEAD)).unwrap_or(0)
}

/// Where in the file a letter lies, and how long it is: under 1024 bytes.
///
/// # Safety
/// `table` must be readable for `len` bytes, `at` and `size` writable.
#[no_mangle]
pub unsafe extern "C" fn foil_outline_find(table: *const u8, len: usize, code: u32, at: *mut usize, size: *mut usize) -> bool {
    if table.is_null() || at.is_null() || size.is_null() {
        return false;
    }
    let Some(face) = Face::new(core::slice::from_raw_parts(table, len)) else { return false };
    let Some((from, n)) = face.find(code).and_then(|n| face.place(n)) else { return false };
    *at = len + from;
    *size = n;
    true
}

/// # Safety
/// `table` must be readable for `len` bytes and `ink` for `ink_len`, `out` writable.
#[no_mangle]
pub unsafe extern "C" fn foil_outline_measure(table: *const u8, len: usize, ink: *const u8, ink_len: usize, code: u32, size: f32, out: *mut Place) -> bool {
    if table.is_null() || ink.is_null() || out.is_null() {
        return false;
    }
    let Some(face) = Face::with(core::slice::from_raw_parts(table, len), code, core::slice::from_raw_parts(ink, ink_len)) else { return false };
    let Some(place) = measure(&face, code, size) else { return false };
    *out = place;
    true
}

/// `sum` has room for (w + 2) * h + 1 floats.
///
/// # Safety
/// `table` must be readable for `len` bytes and `ink` for `ink_len`; `out` writable for `stride` * h bytes and `sum` for its floats.
#[no_mangle]
pub unsafe extern "C" fn foil_outline_draw(table: *const u8, len: usize, ink: *const u8, ink_len: usize, code: u32, size: f32, place: *const Place, out: *mut u8, stride: usize, sum: *mut f32) -> bool {
    if table.is_null() || ink.is_null() || place.is_null() || out.is_null() || sum.is_null() {
        return false;
    }
    let p = *place;
    if p.w <= 0 || p.h <= 0 || p.w > 1024 || p.h > 1024 {
        return false;
    }
    let Some(face) = Face::with(core::slice::from_raw_parts(table, len), code, core::slice::from_raw_parts(ink, ink_len)) else { return false };
    draw(&face, code, size, &p, core::slice::from_raw_parts_mut(out, stride * p.h as usize), stride, core::slice::from_raw_parts_mut(sum, room(&p))).is_some()
}

#[cfg(any(test, feature = "tool"))]
pub mod press;
