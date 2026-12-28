//! WAV: a header, then samples as they are. 8, 16, 24 and 32 bits, and floats.

use crate::Piece;

const FRAMES: usize = 1152;

pub struct Wav {
    is_open: bool,
    is_playing: bool,
    is_float: bool,
    sides: u16,
    bytes: u16, // of one sample
    rate: u32,
    skip: usize,
}

fn small(b: &[u8]) -> u16 {
    u16::from_le_bytes([b[0], b[1]])
}
fn wide(b: &[u8]) -> u32 {
    u32::from_le_bytes([b[0], b[1], b[2], b[3]])
}

impl Wav {
    /// Whatever stood before the sound is behind it.
    pub fn jump(&mut self) {
        self.is_playing |= self.bytes != 0;
        self.skip = 0;
    }

    fn sample(&self, b: &[u8]) -> i16 {
        match (self.bytes, self.is_float) {
            (1, _) => (b[0] as i16 - 128) << 8,
            (2, _) => i16::from_le_bytes([b[0], b[1]]),
            (4, true) => (f32::from_le_bytes([b[0], b[1], b[2], b[3]]) * 32767.0) as i16, // `as` keeps it inside
            (n, _) => i16::from_le_bytes([b[n as usize - 2], b[n as usize - 1]]),
        }
    }

    /// The next chunk before the sound, or None when it has to arrive first.
    fn header(&mut self, data: &[u8], ended: bool) -> Piece {
        if !self.is_open {
            if data.len() < 12 {
                return Piece::skip(if ended { data.len() } else { 0 });
            }
            self.is_open = true;
            return Piece::skip(12);
        }
        let Some(head) = data.get(..8) else { return Piece::skip(if ended { data.len() } else { 0 }) };
        let size = wide(&head[4..]) as usize;
        if &head[..4] == b"data" {
            if self.bytes == 0 {
                return Piece::skip(data.len());
            }
            self.is_playing = true;
            return Piece::skip(8);
        }
        if &head[..4] == b"fmt " && size >= 16 {
            let Some(f) = data.get(8..8 + size.min(40)) else { return Piece::skip(if ended { data.len() } else { 0 }) };
            let kind = if small(f) == 0xfffe && f.len() >= 26 { small(&f[24..]) } else { small(f) };
            let bytes = small(&f[14..]) / 8;
            let good = matches!((kind, bytes), (1, 1..=4) | (3, 4)) && small(&f[2..]) > 0 && wide(&f[4..]) > 0;
            (self.sides, self.rate, self.bytes, self.is_float) = (small(&f[2..]), wide(&f[4..]), if good { bytes } else { 0 }, kind == 3);
        }
        self.skip = 8 + size + (size & 1);
        self.pass(data)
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
            return self.header(data, ended);
        }
        let one = self.bytes as usize;
        let block = one * self.sides as usize;
        let frames = (data.len() / block).min(FRAMES);
        if frames == 0 {
            return Piece::skip(if ended { data.len() } else { 0 });
        }
        let right = if self.sides > 1 { one } else { 0 };
        for (from, to) in data.chunks_exact(block).zip(out.chunks_exact_mut(2)).take(frames) {
            to[0] = self.sample(from);
            to[1] = self.sample(&from[right..]);
        }
        Piece { used: frames * block, frames, rate: self.rate }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn new() -> Wav {
        Wav { is_open: false, is_playing: false, is_float: false, sides: 0, bytes: 0, rate: 0, skip: 0 }
    }

    fn file(kind: u16, sides: u16, bits: u16, sound: &[u8]) -> Vec<u8> {
        let mut f = b"RIFF\0\0\0\0WAVELIST\x05\0\0\0abcde\0fmt \x10\0\0\0".to_vec();
        f.extend(kind.to_le_bytes());
        f.extend(sides.to_le_bytes());
        f.extend(48000u32.to_le_bytes());
        f.extend((48000 * sides as u32 * bits as u32 / 8).to_le_bytes());
        f.extend((sides * bits / 8).to_le_bytes());
        f.extend(bits.to_le_bytes());
        f.extend(b"data");
        f.extend((sound.len() as u32).to_le_bytes());
        f.extend(sound);
        f
    }

    fn play(file: &[u8], step: usize) -> Vec<i16> {
        let (mut w, mut have, mut all, mut out) = (new(), vec![], vec![], [0i16; crate::MOST]);
        let mut feed = file.chunks(step);
        loop {
            let more = feed.next();
            have.extend_from_slice(more.unwrap_or(&[]));
            loop {
                let p = w.next(&have, more.is_none(), &mut out);
                if p.used == 0 {
                    break;
                }
                have.drain(..p.used);
                all.extend_from_slice(&out[..p.frames * 2]);
            }
            if more.is_none() {
                return all;
            }
        }
    }

    #[test]
    fn every_width_says_the_same() {
        let bytes = |v: &[i16], f: &dyn Fn(i16) -> Vec<u8>| v.iter().flat_map(|&s| f(s)).collect::<Vec<u8>>();
        let v = [0i16, 256, -256, 32512, -32768, 512];
        for step in [1, 7, 4096] {
            assert_eq!(play(&file(1, 2, 16, &bytes(&v, &|s| s.to_le_bytes().to_vec())), step), v);
            assert_eq!(play(&file(1, 2, 8, &bytes(&v, &|s| vec![((s >> 8) + 128) as u8])), step), v);
            assert_eq!(play(&file(1, 2, 24, &bytes(&v, &|s| ((s as i32) << 8).to_le_bytes()[..3].to_vec())), step), v);
            assert_eq!(play(&file(1, 2, 32, &bytes(&v, &|s| ((s as i32) << 16).to_le_bytes().to_vec())), step), v);
            assert_eq!(play(&file(1, 1, 16, &bytes(&v[..2], &|s| s.to_le_bytes().to_vec())), step), [0, 0, 256, 256]);
        }
        let loud = play(&file(3, 1, 32, &2.0f32.to_le_bytes()), 100);
        assert_eq!(loud, [32767, 32767], "a float too loud is cut, not turned over");
    }

    #[test]
    fn what_cannot_be_played_comes_to_an_end() {
        assert!(play(&file(2, 2, 4, &[1; 5000]), 1000).is_empty());
        assert!(play(&file(1, 0, 16, &[1; 5000]), 1000).is_empty());
        assert!(play(b"RIFF", 1).is_empty() && play(&[0xff; 9000], 100).is_empty());
    }
}
