//! The sound out of what a radio station packs it in: bare, in a transport stream (MPEG-TS), or in pieces of MP4. What
//! comes out is MP3 or ADTS, for lib.rs.

/// foil_tune_kind_t
const MP3: u8 = 0;
const AAC: u8 = 4;

const HELD: usize = 32 * 1024;
const PACKET: usize = 188;
const SIZES: usize = 2048;
const RUNS: usize = 8;
/// Enough of a bare stream to tell what it is.
const SNIFF: usize = 8 * 1024;

#[derive(PartialEq, Clone, Copy)]
#[repr(u8)]
enum As {
    Unknown = 0,
    Bare,
    Transport,
    Boxes,
    Strange,
}

/// All zeros is one that has seen nothing yet.
pub struct Unwrap {
    is: As,
    pub tune: u8,
    is_told: bool, // `tune` is right
    skip: usize,
    have: usize,
    held: [u8; HELD],
    ts: Transport,
    mp4: Boxes,
}

struct Transport {
    map: u16,
    sound: u16,
}

struct Boxes {
    at: u32,   // since the last moof began
    left: u64, // of the box that is passed by, or of the sound
    in_sound: bool,
    in_head: bool, // a moov or moof is collected whole, `left` is its size
    track: u32,
    size: u32, // of each piece, where nothing else is said
    adts: [u8; 7],
    sizes: [u16; SIZES],
    runs: [(u32, u16); RUNS], // where they begin, and how many are in each
    run: usize,
    piece: usize,
    done: usize, // of this piece
    in_run: u16,
}

fn u16_at(b: &[u8], at: usize) -> Option<u32> {
    Some(u32::from(u16::from_be_bytes(b.get(at..at + 2)?.try_into().ok()?)))
}
fn u32_at(b: &[u8], at: usize) -> Option<u32> {
    Some(u32::from_be_bytes(b.get(at..at + 4)?.try_into().ok()?))
}

/// The boxes in a box: (name, what is in it).
fn boxes(b: &[u8]) -> impl Iterator<Item = (&[u8], &[u8])> {
    let mut at = 0;
    core::iter::from_fn(move || {
        let size = u32_at(b, at)? as usize;
        let name = b.get(at + 4..at + 8)?;
        let inside = b.get(at + 8..at.checked_add(size)?)?;
        at += size;
        Some((name, inside))
    })
}
fn inner<'a>(b: &'a [u8], name: &[u8]) -> Option<&'a [u8]> {
    boxes(b).find(|(n, _)| *n == name).map(|(_, i)| i)
}

type Put<'a> = &'a mut dyn FnMut(&[u8], u8) -> bool;

impl Unwrap {
    /// Another file of the same stream begins.
    pub fn file(&mut self) {
        self.is = As::Unknown;
        (self.skip, self.have) = (0, 0);
        (self.mp4.left, self.mp4.in_sound, self.mp4.in_head) = (0, false, false);
    }
    /// It is something that cannot be played.
    pub fn is_strange(&self) -> bool {
        self.is == As::Strange
    }

    /// `put` gets the sound and what kind it is; false from it ends this too.
    pub fn next(&mut self, mut data: &[u8], put: Put) -> bool {
        while !data.is_empty() {
            let n = self.skip.min(data.len());
            self.skip -= n;
            data = &data[n..];
            if data.is_empty() {
                break;
            }
            match self.is {
                As::Unknown => {
                    data = self.hold(data, SNIFF);
                    if !self.look(false, put) {
                        return false;
                    }
                }
                As::Bare => return put(data, self.tune),
                As::Transport => {
                    if self.have == 0 && data[0] != 0x47 {
                        data = &data[1..];
                        continue;
                    }
                    data = self.hold(data, PACKET);
                    if self.have == PACKET {
                        self.have = 0;
                        if !self.packet(put) {
                            return false;
                        }
                    }
                }
                As::Boxes => match self.boxed(data, put) {
                    Some(n) => data = &data[n..],
                    None => return false,
                },
                As::Strange => return false,
            }
        }
        true
    }

    /// The file is over: what was too short to tell is looked at as it is.
    pub fn end(&mut self, put: Put) -> bool {
        self.is != As::Unknown || self.have == 0 || self.look(true, put)
    }

    fn hold<'a>(&mut self, data: &'a [u8], upto: usize) -> &'a [u8] {
        let n = data.len().min(upto - self.have.min(upto));
        self.held[self.have..self.have + n].copy_from_slice(&data[..n]);
        self.have += n;
        &data[n..]
    }

    /// What is it? What is held goes on its way once that is known.
    fn look(&mut self, ended: bool, put: Put) -> bool {
        const NAMES: [&[u8]; 9] = [b"ftyp", b"styp", b"moof", b"moov", b"sidx", b"emsg", b"prft", b"free", b"skip"];
        let h = &self.held[..self.have];
        if h.len() < 16 && !ended {
            return true;
        }
        if h.len() >= 10 && &h[..3] == b"ID3" {
            let size = 10 + h[6..10].iter().fold(0, |n, &b| n << 7 | usize::from(b & 127));
            let n = size.min(self.have);
            self.skip = size - n;
            self.held.copy_within(n..self.have, 0);
            self.have -= n;
            return self.have == 0 || self.look(ended, put);
        }
        if h[0] == 0x47 && h.get(PACKET).is_none_or(|&b| b == 0x47) && (h.len() > PACKET || ended) {
            self.is = As::Transport;
        } else if h[0] == 0x47 && h.len() <= PACKET {
            return true;
        } else if h.len() >= 8 && NAMES.contains(&&h[4..8]) {
            self.is = As::Boxes;
        } else if [&b"OggS"[..], b"fLaC", b"RIFF", b"<!DO", b"<htm", b"<HTM"].iter().any(|n| h.starts_with(n)) {
            self.is = As::Strange;
            return false;
        } else {
            if self.have < SNIFF && !ended {
                return true;
            }
            self.is = As::Bare;
            self.tune = if is_adts(h) { AAC } else { MP3 };
            self.is_told = true;
            let n = core::mem::take(&mut self.have);
            return put(&self.held[..n], self.tune);
        }
        // Once more, as what it is. It is no longer than SNIFF, and what is behind that in `held` is free.
        let n = core::mem::take(&mut self.have);
        self.held.copy_within(..n, HELD - SNIFF);
        let mut at = HELD - SNIFF;
        let end = at + n;
        while at < end {
            let mut bite = [0; 256];
            let n = bite.len().min(end - at);
            bite[..n].copy_from_slice(&self.held[at..at + n]);
            at += n;
            if !self.next(&bite[..n], put) {
                return false;
            }
        }
        true
    }

    fn packet(&mut self, put: Put) -> bool {
        let p = &self.held[..PACKET];
        let (begins, pid) = (p[1] & 0x40 != 0, u16::from(p[1] & 31) << 8 | u16::from(p[2]));
        let mut at = 4;
        if p[3] & 0x20 != 0 {
            at += 1 + usize::from(p[4]);
        }
        if p[3] & 0x10 == 0 || at >= PACKET || p[3] & 0xc0 != 0 {
            return true;
        }
        let b = &p[at..];
        if begins && (pid == 0 || (pid == self.ts.map && pid != 0)) {
            // A table: behind the byte that says where it begins.
            let Some(t) = b.get(1 + usize::from(b[0])..) else { return true };
            let Some(size) = u16_at(t, 1).map(|n| (n & 0xfff) as usize) else { return true };
            let Some(t) = t.get(..(3 + size).saturating_sub(4)) else { return true };
            if pid == 0 {
                let mut at = 8;
                while let (Some(program), Some(map)) = (u16_at(t, at), u16_at(t, at + 2)) {
                    if program != 0 {
                        self.ts.map = (map & 0x1fff) as u16;
                        break;
                    }
                    at += 4;
                }
            } else if t.len() > 12 {
                let mut at = 12 + (u16_at(t, 10).unwrap_or(0) & 0xfff) as usize;
                while let (Some(&kind), Some(pid), Some(more)) = (t.get(at), u16_at(t, at + 1), u16_at(t, at + 3)) {
                    if matches!(kind, 0x0f | 0x03 | 0x04) {
                        self.ts.sound = (pid & 0x1fff) as u16;
                        self.tune = if kind == 0x0f { AAC } else { MP3 };
                        self.is_told = true;
                        break;
                    }
                    at += 5 + (more & 0xfff) as usize;
                }
            }
            return true;
        }
        if pid != self.ts.sound || pid == 0 {
            return true;
        }
        let from = if begins && b.len() > 9 && b[..3] == [0, 0, 1] { 9 + usize::from(b[8]) } else { 0 };
        b.get(from..).is_none_or(|b| b.is_empty() || put(b, self.tune))
    }

    /// How much of it was taken.
    fn boxed(&mut self, data: &[u8], put: Put) -> Option<usize> {
        let m = &mut self.mp4;
        if m.in_head {
            let n = data.len().min(m.left as usize - self.have);
            self.held[self.have..self.have + n].copy_from_slice(&data[..n]);
            self.have += n;
            m.at = m.at.wrapping_add(n as u32);
            if self.have as u64 == m.left {
                let b = &self.held[..self.have];
                match b.get(4..8) {
                    Some(b"moov") => m.track(&b[8..]),
                    _ => m.pieces(&b[8..]),
                };
                (m.in_head, m.left, self.have) = (false, 0, 0);
                self.tune = AAC;
                self.is_told = true;
            }
            return Some(n);
        }
        if m.left > 0 {
            let n = data.len().min(usize::try_from(m.left).unwrap_or(usize::MAX));
            if m.in_sound && !m.sound(&data[..n], put) {
                return None;
            }
            m.left -= n as u64;
            m.at = m.at.wrapping_add(n as u32);
            return Some(n);
        }
        let n = data.len().min(8 - self.have.min(8));
        self.held[self.have..self.have + n].copy_from_slice(&data[..n]);
        self.have += n;
        if self.have < 8 {
            return Some(n);
        }
        let (size, name) = (u32_at(&self.held, 0)?, &self.held[4..8]);
        m.in_sound = name == b"mdat";
        m.in_head = name == b"moov" || name == b"moof";
        if name == b"moof" {
            m.at = 0;
        }
        m.at = m.at.wrapping_add(8);
        // One that says no size goes on to the end; one of more than 4 GB is no radio.
        let size = match size {
            0 => u64::MAX,
            2..=7 => return self.strange(),
            1 => return self.strange(),
            n => u64::from(n),
        };
        if m.in_head {
            if size > HELD as u64 {
                return self.strange();
            }
            m.left = size;
        } else {
            m.left = size - 8;
            self.have = 0;
        }
        Some(n)
    }
    fn strange(&mut self) -> Option<usize> {
        self.is = As::Strange;
        None
    }
}

impl Boxes {
    /// Which track the sound is, and what it is like.
    fn track(&mut self, moov: &[u8]) -> Option<()> {
        for (_, trak) in boxes(moov).filter(|(n, _)| *n == b"trak") {
            let media = inner(trak, b"mdia")?;
            if inner(media, b"hdlr")?.get(8..12)? != b"soun" {
                continue;
            }
            let head = inner(trak, b"tkhd")?;
            self.track = u32_at(head, if head.first()? == &1 { 20 } else { 12 })?;
            let kinds = inner(inner(inner(media, b"minf")?, b"stbl")?, b"stsd")?;
            let sound = inner(kinds.get(8..)?, b"mp4a")?;
            self.adts = like(inner(sound.get(28..)?, b"esds")?.get(4..)?)?;
            break;
        }
        for (_, t) in boxes(inner(moov, b"mvex")?).filter(|(n, _)| *n == b"trex") {
            if u32_at(t, 4)? == self.track {
                self.size = u32_at(t, 16)?;
            }
        }
        Some(())
    }

    /// Where the pieces of sound lie in what follows.
    fn pieces(&mut self, moof: &[u8]) -> Option<()> {
        self.runs = [(0, 0); RUNS];
        (self.run, self.piece, self.done, self.in_run) = (0, 0, 0, 0);
        let (mut run, mut piece) = (0, 0);
        for (_, traf) in boxes(moof).filter(|(n, _)| *n == b"traf") {
            let head = inner(traf, b"tfhd")?;
            let flags = u32_at(head, 0)?;
            if u32_at(head, 4)? != self.track {
                continue;
            }
            let mut at = 8;
            for (bit, size) in [(1, 8), (2, 4), (8, 4)] {
                at += if flags & bit != 0 { size } else { 0 };
            }
            let each = if flags & 0x10 != 0 { u32_at(head, at)? } else { self.size };
            let mut from = moof.len() as u32 + 16;
            for (_, t) in boxes(traf).filter(|(n, _)| *n == b"trun") {
                let (flags, count) = (u32_at(t, 0)?, u32_at(t, 4)? as usize);
                let mut at = 8;
                if flags & 1 != 0 {
                    from = u32_at(t, at)?;
                    at += 4;
                }
                at += if flags & 4 != 0 { 4 } else { 0 };
                if run == RUNS || count > SIZES - piece {
                    return None;
                }
                self.runs[run] = (from, count as u16);
                run += 1;
                for _ in 0..count {
                    at += if flags & 0x100 != 0 { 4 } else { 0 };
                    let size = if flags & 0x200 != 0 { u32_at(t, at)? } else { each };
                    at += [0x200, 0x400, 0x800].iter().filter(|&&f| flags & f != 0).count() * 4;
                    self.sizes[piece] = u16::try_from(size).ok().filter(|&n| n < 8185)?;
                    piece += 1;
                    from = from.wrapping_add(size);
                }
            }
        }
        Some(())
    }

    /// A part of an mdat, which begins at `self.at`. Each piece gets the head that ADTS gives it.
    fn sound(&mut self, mut data: &[u8], put: Put) -> bool {
        let mut at = self.at;
        while !data.is_empty() && self.run < RUNS && self.adts[0] != 0 {
            let (from, count) = self.runs[self.run];
            if self.in_run == count {
                self.run += 1;
                self.in_run = 0;
                continue;
            }
            if self.in_run == 0 && self.done == 0 && at < from {
                let n = data.len().min((from - at) as usize);
                data = &data[n..];
                at += n as u32;
                continue;
            }
            let size = usize::from(self.sizes[self.piece]);
            if self.done == 0 && size > 0 {
                let (mut head, all) = (self.adts, size + 7);
                head[3] |= (all >> 11) as u8;
                head[4] = (all >> 3) as u8;
                head[5] = (all << 5) as u8 | 0x1f;
                if !put(&head, AAC) {
                    return false;
                }
            }
            let n = data.len().min(size - self.done);
            if n > 0 && !put(&data[..n], AAC) {
                return false;
            }
            data = &data[n..];
            at += n as u32;
            self.done += n;
            if self.done == size {
                self.done = 0;
                self.piece += 1;
                self.in_run += 1;
            }
        }
        true
    }
}

/// The head of ADTS, but for its size, out of an esds.
fn like(mut b: &[u8]) -> Option<[u8; 7]> {
    /// One inside the other: what follows the size of the one that is asked for.
    fn open<'a>(b: &'a [u8], tag: u8) -> Option<&'a [u8]> {
        let mut at = 1;
        if *b.first()? != tag {
            return None;
        }
        while b.get(at)? & 0x80 != 0 {
            at += 1;
        }
        b.get(at + 1..)
    }
    b = open(b, 3)?;
    let flags = *b.get(2)?;
    if flags & 0xe0 != 0 {
        return None;
    }
    b = open(b.get(3..)?, 4)?;
    let conf = open(b.get(13..)?, 5)?;
    let (a, c) = (*conf.first()?, *conf.get(1)?);
    let (mut kind, rate, sides) = (a >> 3, (a & 7) << 1 | c >> 7, c >> 3 & 15);
    // The upper half that is packed apart is left out: the lower one is of the plain kind.
    if kind == 5 || kind == 29 {
        kind = 2;
    }
    if kind != 2 || rate > 11 {
        return None;
    }
    Some([0xff, 0xf1, 1 << 6 | rate << 2 | sides >> 2, sides << 6, 0, 0x1f, 0xfc])
}

/// Three heads, each where the one before says.
fn is_adts(b: &[u8]) -> bool {
    (0..b.len().saturating_sub(7)).any(|mut at| {
        (0..3).all(|_| {
            let Some(h) = b.get(at..at + 6) else { return false };
            let size = usize::from(h[3] & 3) << 11 | usize::from(h[4]) << 3 | usize::from(h[5]) >> 5;
            at += size;
            h[0] == 0xff && h[1] & 0xf6 == 0xf0 && h[2] >> 2 & 15 < 12 && size > 7
        })
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    static ADTS: &[u8] = include_bytes!("../../../tests/tone.aac");
    static TS: &[u8] = include_bytes!("../../../tests/tone_aac.ts");
    static MP4: &[u8] = include_bytes!("../../../tests/tone_aac.mp4");
    static SONG: &[u8] = include_bytes!("../../../tests/tone.mp3");

    fn out(data: &[u8], step: usize) -> (Vec<u8>, u8, bool) {
        let mut u = unsafe { Box::<Unwrap>::new_zeroed().assume_init() };
        let (mut all, mut tune) = (Vec::new(), 99);
        let mut put = |b: &[u8], t: u8| {
            all.extend_from_slice(b);
            tune = t;
            true
        };
        let good = data.chunks(step).all(|p| u.next(p, &mut put)) && u.end(&mut put);
        (all, tune, good)
    }
    /// The pieces without their heads, which tell of more than the sound.
    fn bare(mut b: &[u8]) -> Vec<&[u8]> {
        let mut all = Vec::new();
        while b.len() > 7 {
            assert_eq!(b[0], 0xff);
            let size = usize::from(b[3] & 3) << 11 | usize::from(b[4]) << 3 | usize::from(b[5]) >> 5;
            all.push(&b[7..size]);
            b = &b[size..];
        }
        all
    }

    #[test]
    fn the_same_sound_comes_out_of_each() {
        for step in [1, 7, 188, 1000, 100_000] {
            assert_eq!(out(ADTS, step), (ADTS.to_vec(), AAC, true));
            assert_eq!(out(TS, step), (ADTS.to_vec(), AAC, true));
            let (mp4, tune, good) = out(MP4, step);
            assert!(good && tune == AAC && bare(&mp4) == bare(ADTS), "{step} {} {}", mp4.len(), ADTS.len());
        }
        assert_eq!(&bare(&out(MP4, 999).0).len(), &bare(ADTS).len());
        let (song, tune, good) = out(SONG, 700);
        assert!(good && tune == MP3 && SONG.ends_with(&song));
    }

    #[test]
    fn a_tag_before_it_is_left_out() {
        let mut with = b"ID3\x04\0\0\0\0\x4e\x20".to_vec();
        with.extend(vec![0xff; 0x4e << 7 | 0x20]);
        with.extend_from_slice(ADTS);
        assert_eq!(out(&with, 777).0, ADTS);
    }

    #[test]
    fn a_page_is_no_sound() {
        assert!(!out(b"<!DOCTYPE html><html><body>Not found</body></html>", 9).2);
        assert!(!out(b"OggS\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 9).2);
    }

    #[test]
    fn damage_does_no_harm() {
        let mut seed = 7u32;
        for round in 0..600 {
            let mut bad = if round % 2 == 0 { TS.to_vec() } else { MP4.to_vec() };
            for _ in 0..30 {
                seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
                let n = if round % 4 < 2 { 2000 } else { bad.len() };
                bad[(seed >> 8) as usize % n] = seed as u8;
            }
            out(&bad, 1460);
        }
    }
}
