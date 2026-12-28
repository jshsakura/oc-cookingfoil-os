//! The smallest console there is: a square that the cross moves, a tone that A plays, and a battery that counts
//! how often. Its games are 8 bytes, "DEMO", the ground and the square in RGB565.
//!
//! To begin a core, copy this folder: rust/cores/README.md.
#![cfg_attr(not(test), no_std)]

use foilcore::{foil_core, key, About, Back, Cart, Fail, Machine, Sound, Spot, Zeroed, RATE};

const W: usize = 160;
const H: usize = 120;
const SIDE: usize = 16;
const FRAME_US: u32 = 16667;

pub struct Demo;

pub struct State {
    x: u32,
    y: u32,
    was: u32,
    /// Of the tone, and of a sample that the frame did not fill.
    phase: u32,
    rest: u32,
    ground: u16,
    square: u16,
    drawn: bool,
}
// Numbers and a bool: all zeros are a good State.
unsafe impl Zeroed for State {}

impl Machine for Demo {
    type Quick = State;
    /// What the battery keeps.
    type Big = [u8; 32];
    const ABOUT: About = About {
        id: c"demo",
        label: c"Demo",
        extensions: c"demo",
        width: W as u16,
        height: H as u16,
        keys: 0,
        frame_us: FRAME_US,
        rom_most: 8,
        whole: true,
        spot: 1,
    };

    fn start(q: &mut State, _: &mut Self::Big, cart: &Cart) -> Result<(), Fail> {
        let &[b'D', b'E', b'M', b'O', a, b, c, d] = cart.rom() else {
            return Err(cart.fail(c"The game file could not be read"));
        };
        q.ground = u16::from_le_bytes([a, b]);
        q.square = u16::from_le_bytes([c, d]);
        Ok(())
    }

    fn frame(q: &mut State, kept: &mut Self::Big, _: &Cart, keys: u32, picture: Option<&mut [u16]>, sound: &mut Sound) -> Result<bool, Fail> {
        let was = (q.x, q.y);
        let held = |k| (keys & k != 0) as u32;
        q.x = (q.x + held(key::RIGHT)).saturating_sub(held(key::LEFT)).min((W - SIDE) as u32);
        q.y = (q.y + held(key::DOWN)).saturating_sub(held(key::UP)).min((H - SIDE) as u32);
        if keys & !q.was & key::A != 0 {
            let n = u32::from_le_bytes([kept[0], kept[1], kept[2], kept[3]]).wrapping_add(1);
            kept[..4].copy_from_slice(&n.to_le_bytes());
        }
        q.was = keys;

        q.rest += (RATE as u64 * FRAME_US as u64 % 1_000_000) as u32;
        let pairs = RATE as u64 * FRAME_US as u64 / 1_000_000 + (q.rest / 1_000_000) as u64;
        q.rest %= 1_000_000;
        for _ in 0..pairs {
            q.phase = q.phase.wrapping_add((440u64 << 32).wrapping_div(RATE as u64) as u32);
            let v = if keys & key::A == 0 { 0 } else if q.phase >> 31 == 0 { 3000 } else { -3000 };
            sound.push(v, v);
        }

        let is_new = !q.drawn || was != (q.x, q.y);
        if let Some(picture) = picture {
            for (y, row) in picture.chunks_exact_mut(W).enumerate() {
                for (x, p) in row.iter_mut().enumerate() {
                    let is_in = x.wrapping_sub(q.x as usize) < SIDE && y.wrapping_sub(q.y as usize) < SIDE;
                    *p = if is_in { q.square } else { q.ground };
                }
            }
            q.drawn = true;
        }
        Ok(is_new)
    }

    fn battery<'a>(_: &'a mut State, kept: &'a mut Self::Big) -> Option<&'a mut [u8]> {
        Some(kept)
    }

    fn save(q: &State, kept: &Self::Big, spot: &mut Spot) {
        for v in [q.x, q.y, q.was, q.phase, q.rest] {
            spot.put_u32(v);
        }
        spot.put(kept);
    }
    fn load(q: &mut State, kept: &mut Self::Big, _: &Cart, back: &mut Back) {
        q.x = back.take_u32().min((W - SIDE) as u32);
        q.y = back.take_u32().min((H - SIDE) as u32);
        q.was = back.take_u32();
        q.phase = back.take_u32();
        q.rest = back.take_u32() % 1_000_000;
        q.drawn = false;
        back.take(kept);
    }
}

foil_core!(foil_core_demo, Demo);

#[cfg(test)]
mod tests {
    use super::*;
    use foilcore::run::{check, Playing};

    const GAME: &[u8] = b"DEMO\x1f\x00\xe0\xff";

    #[test]
    fn it_keeps_the_rules() {
        for (rule, held) in check(&foil_core_demo, GAME, "demo", 300) {
            assert_eq!(held, Ok(()), "{rule}");
        }
    }
    #[test]
    fn it_plays() {
        let mut p = Playing::new(&foil_core_demo, GAME, "demo").unwrap();
        for _ in 0..60 {
            p.frame(key::RIGHT | key::A, true).unwrap();
        }
        assert_eq!((p.picture[60], p.picture[59], p.sound.len() / 2), (0xffe0, 0x001f, 32000));
        assert_eq!(p.battery()[0], 1);
        assert_eq!(Playing::new(&foil_core_demo, b"DEMO", "demo").err().unwrap(), "The game file could not be read");
    }
}
