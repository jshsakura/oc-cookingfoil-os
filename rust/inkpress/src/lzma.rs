//! Unpacks LZMA, for what the firmware carries and needs whole: fonts and icons.
//!
//! The data is raw LZMA1 with a head of its own: the property byte, then the size that comes out
//! as a little endian u32 (tools/pack_asset.py writes it). The output is the dictionary, so
//! nothing else is held in memory but the chances, PROBS of them.
use core::cmp::min;

/// Enough for literals that look at up to four bits (lc + lp <= 4).
pub const PROBS: usize = LIT + (0x300 << 4);

pub(crate) const HALF: u16 = 1 << 10;
pub(crate) const MATCH: usize = 0; // 12 states x 16
pub(crate) const REP: usize = MATCH + 192;
pub(crate) const REP0: usize = REP + 12;
pub(crate) const REP1: usize = REP0 + 12;
pub(crate) const REP2: usize = REP1 + 12;
pub(crate) const REP0_LONG: usize = REP2 + 12; // 12 x 16
pub(crate) const SLOT: usize = REP0_LONG + 192; // 4 x 64
pub(crate) const NEAR: usize = SLOT + 256; // 128
pub(crate) const ALIGN: usize = NEAR + 128; // 16
pub(crate) const LEN: usize = ALIGN + 16; // 2 + 16 x 8 + 16 x 8 + 256
pub(crate) const LEN_SIZE: usize = 2 + 128 + 128 + 256;
pub(crate) const REP_LEN: usize = LEN + LEN_SIZE;
pub(crate) const LIT: usize = REP_LEN + LEN_SIZE;

struct Coder<'a> {
    data: &'a [u8],
    at: usize,
    range: u32,
    code: u32,
}

impl Coder<'_> {
    #[inline(always)]
    fn refill(&mut self) {
        if self.range < 1 << 24 {
            self.range <<= 8;
            // Past the end come zeroes; the size of the output bounds how long that goes on.
            let v = if self.at < self.data.len() { self.data[self.at] } else { 0 };
            self.at += 1;
            self.code = self.code << 8 | v as u32;
        }
    }

    #[inline(always)]
    fn bit(&mut self, p: &mut u16) -> usize {
        let bound = (self.range >> 11) * *p as u32;
        let bit = if self.code < bound {
            self.range = bound;
            *p += (2048 - *p) >> 5;
            0
        } else {
            self.range -= bound;
            self.code -= bound;
            *p -= *p >> 5;
            1
        };
        self.refill();
        bit
    }

    #[inline(always)]
    fn tree(&mut self, p: &mut [u16], bits: u32) -> usize {
        let mut m = 1;
        for _ in 0..bits {
            m = m << 1 | self.bit(&mut p[m]);
        }
        m - (1 << bits)
    }

    fn back_tree(&mut self, p: &mut [u16], bits: u32) -> usize {
        let (mut m, mut v) = (1, 0);
        for i in 0..bits {
            let b = self.bit(&mut p[m]);
            m = m << 1 | b;
            v |= b << i;
        }
        v
    }

    fn plain(&mut self, bits: u32) -> usize {
        let mut v = 0;
        for _ in 0..bits {
            self.range >>= 1;
            let b = (self.code >= self.range) as u32;
            self.code -= self.range * b;
            v = v << 1 | b as usize;
            self.refill();
        }
        v
    }

    fn length(&mut self, p: &mut [u16], place: usize) -> usize {
        if self.bit(&mut p[0]) == 0 {
            self.tree(&mut p[2 + place * 8..][..8], 3)
        } else if self.bit(&mut p[1]) == 0 {
            8 + self.tree(&mut p[130 + place * 8..][..8], 3)
        } else {
            16 + self.tree(&mut p[258..][..256], 8)
        }
    }
}

/// How many bytes come out.
pub fn size(data: &[u8]) -> Option<usize> {
    Some(u32::from_le_bytes(data.get(1..5)?.try_into().ok()?) as usize)
}

/// Fills `out` to its end. None when the data is broken; `out` may then hold anything.
pub fn unpack(data: &[u8], out: &mut [u8], probs: &mut [u16]) -> Option<()> {
    if size(data)? != out.len() || *data.get(5)? != 0 {
        return None;
    }
    run::<PROBS>(data[0], &data[6..], out, probs)
}

/// The same for the bare stream behind the property byte, without the zero every stream begins with.
///
/// ROOM chances are enough for literals that look at up to log2((ROOM - LIT) / 0x300) bits.
pub fn run<const ROOM: usize>(props: u8, data: &[u8], out: &mut [u8], probs: &mut [u16]) -> Option<()> {
    let props = props as usize;
    if props >= 9 * 5 * 5 {
        return None;
    }
    let (lc, lp, pb) = (props % 9, props / 9 % 5, props / 45);
    if LIT + (0x300 << (lc + lp)) > ROOM {
        return None;
    }
    let p: &mut [u16; ROOM] = probs.get_mut(..ROOM)?.try_into().ok()?;
    p[..LIT + (0x300 << (lc + lp))].fill(HALF);
    let mut c = Coder { data, at: 4, range: u32::MAX, code: 0 };
    c.code = (0..4).fold(0, |v, i| v << 8 | c.data.get(i).copied().unwrap_or(0) as u32);

    let (mut at, mut state, mut rep) = (0usize, 0usize, [0usize; 4]);
    while at < out.len() {
        let place = at & ((1 << pb) - 1);
        if c.bit(&mut p[MATCH + state * 16 + place]) == 0 {
            let before = if at > 0 { out[at - 1] as usize } else { 0 };
            let set = LIT + 0x300 * ((at & ((1 << lp) - 1)) << lc | before >> (8 - lc));
            let l: &mut [u16; 0x300] = p.get_mut(set..set + 0x300)?.try_into().ok()?;
            let mut m = 1;
            if state >= 7 {
                // After a copy the letter that would have come next is a hint at what it is not.
                let mut hint = *out.get(at.wrapping_sub(rep[0] + 1))? as usize;
                while m < 0x100 {
                    hint <<= 1;
                    let expected = hint >> 8 & 1;
                    let b = c.bit(&mut l[(1 + expected) << 8 | m]);
                    m = m << 1 | b;
                    if b != expected {
                        break;
                    }
                }
            }
            while m < 0x100 {
                m = m << 1 | c.bit(&mut l[m & 0xff]);
            }
            out[at] = m as u8;
            at += 1;
            state = if state < 4 { 0 } else if state < 10 { state - 3 } else { state - 6 };
            continue;
        }
        let len;
        if c.bit(&mut p[REP + state]) == 0 {
            rep = [0, rep[0], rep[1], rep[2]];
            len = 2 + c.length(&mut p[LEN..LEN + LEN_SIZE], place);
            state = if state < 7 { 7 } else { 10 };
            let slot = c.tree(&mut p[SLOT + min(len - 2, 3) * 64..][..64], 6);
            rep[0] = if slot < 4 {
                slot
            } else {
                let bits = (slot >> 1) as u32 - 1;
                let far = (2 | slot & 1) << bits;
                if slot < 14 {
                    // The trees of the nearer distances lie one behind the other.
                    far + c.back_tree(&mut p[NEAR + far - slot..ALIGN], bits)
                } else {
                    far.checked_add(c.plain(bits - 4) << 4)? + c.back_tree(&mut p[ALIGN..ALIGN + 16], 4)
                }
            };
        } else {
            if c.bit(&mut p[REP0 + state]) == 0 {
                if c.bit(&mut p[REP0_LONG + state * 16 + place]) == 0 {
                    state = if state < 7 { 9 } else { 11 };
                    out[at] = *out.get(at.wrapping_sub(rep[0] + 1))?;
                    at += 1;
                    continue;
                }
            } else if c.bit(&mut p[REP1 + state]) == 0 {
                rep.swap(0, 1);
            } else if c.bit(&mut p[REP2 + state]) == 0 {
                rep = [rep[2], rep[0], rep[1], rep[3]];
            } else {
                rep = [rep[3], rep[0], rep[1], rep[2]];
            }
            len = 2 + c.length(&mut p[REP_LEN..REP_LEN + LEN_SIZE], place);
            state = if state < 7 { 8 } else { 11 };
        }
        let back = rep[0] + 1;
        if back > at || len > out.len() - at {
            return None;
        }
        if back >= len {
            out.copy_within(at - back..at - back + len, at);
        } else {
            for i in at..at + len {
                out[i] = out[i - back];
            }
        }
        at += len;
    }
    Some(())
}

/// The bytes a packed asset gives, 0 when it is none.
///
/// # Safety
/// `data` must be readable for `len` bytes.
#[no_mangle]
pub unsafe extern "C" fn foil_lzma_size(data: *const u8, len: usize) -> usize {
    if data.is_null() { 0 } else { size(core::slice::from_raw_parts(data, len)).unwrap_or(0) }
}

/// The room `work` needs, in bytes.
#[no_mangle]
pub extern "C" fn foil_lzma_work() -> usize {
    PROBS * 2
}

/// # Safety
/// `data` and `out` must be readable (writable) for the sizes given, `work` for foil_lzma_work()
/// bytes on an even address.
#[no_mangle]
pub unsafe extern "C" fn foil_lzma_unpack(data: *const u8, len: usize, out: *mut u8, room: usize, work: *mut u16) -> bool {
    if data.is_null() || out.is_null() || work.is_null() {
        return false;
    }
    let (data, work) = (core::slice::from_raw_parts(data, len), core::slice::from_raw_parts_mut(work, PROBS));
    unpack(data, core::slice::from_raw_parts_mut(out, room), work).is_some()
}

#[cfg(test)]
mod tests {
    use super::*;

    fn asset(name: &str) -> (Vec<u8>, Vec<u8>) {
        let read = |n: String| std::fs::read(n).expect("run tools/pack_asset.py first");
        let dir = std::env::var("FOIL_PACKED").expect("FOIL_PACKED, where the packed assets are");
        (read(format!("{dir}/{name}.lz")), read(format!("../../ui/assets/{name}")))
    }

    #[test]
    fn assets_come_back() {
        for name in ["foil_bold.otf", "foil_more.ttf", "icons.bin"] {
            let (packed, whole) = asset(name);
            let mut out = vec![0; size(&packed).unwrap()];
            unpack(&packed, &mut out, &mut vec![0; PROBS]).unwrap();
            assert!(out == whole, "{name}");
        }
    }

    #[test]
    fn broken_data_ends() {
        let (packed, _) = asset("icons.bin");
        let mut out = vec![0; size(&packed).unwrap()];
        let mut work = vec![0; PROBS];
        assert!(unpack(&packed[..5], &mut out, &mut work).is_none());
        // Whatever is wrong with it, it neither panics nor runs on.
        let mut seed = 1u32;
        for _ in 0..400 {
            let mut bad = packed.clone();
            for _ in 0..4 {
                seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
                let at = 5 + (seed >> 8) as usize % (bad.len() - 5);
                bad[at] ^= (seed >> 3) as u8 | 1;
            }
            let _ = unpack(&bad, &mut out, &mut work);
        }
    }
}
