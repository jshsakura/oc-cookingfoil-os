//! How a card gets from one place and size to another: in one movement that takes as long however many pictures the glass
//! manages meanwhile. Sent elsewhere on its way, it turns off from where it is.

pub const MOVE_MS: u32 = 180;

#[derive(Clone, Copy, PartialEq, Debug)]
pub struct Spot {
    pub x: i32,
    pub y: i32,
    pub w: i32,
    pub h: i32,
}
impl Spot {
    pub const fn new((x, y, w, h): (i32, i32, i32, i32)) -> Spot {
        Spot { x, y, w, h }
    }
}

#[derive(Clone, Copy)]
pub struct Way {
    from: Spot,
    to: Spot,
    since: u32,
}
impl Way {
    pub const fn at(spot: Spot) -> Way {
        Way { from: spot, to: spot, since: 0 }
    }
    /// Where it is now.
    pub fn now(&self, ms: u32) -> Spot {
        let gone = ms.wrapping_sub(self.since);
        if self.from == self.to || gone >= MOVE_MS {
            return self.to;
        }
        // Quick at first, and it settles.
        let left = 1.0 - gone as f32 / MOVE_MS as f32;
        let part = 1.0 - left * left * left;
        let mix = |a: i32, b: i32| a + ((b - a) as f32 * part + if b > a { 0.5 } else { -0.5 }) as i32;
        let (a, b) = (self.from, self.to);
        Spot { x: mix(a.x, b.x), y: mix(a.y, b.y), w: mix(a.w, b.w), h: mix(a.h, b.h) }
    }
    pub fn to(&mut self, to: Spot, ms: u32) {
        if self.to != to {
            *self = Way { from: self.now(ms), to, since: ms };
        }
    }
    pub fn is_there(&self, ms: u32) -> bool {
        self.now(ms) == self.to
    }
}

/// A picture that is kept to be put on the glass at any size: its colours, how solid each pixel is, and of each row from
/// where to where all of it is solid, so that there nothing has to be mixed.
#[derive(Clone, Copy)]
pub struct Cut<'a> {
    pub colors: &'a [u16],
    pub solid: &'a [u8],
    pub spans: &'a [[u16; 2]],
    pub size: (usize, usize),
}
/// The longest run that is all solid in a row.
pub fn span(solid: &[u8]) -> [u16; 2] {
    let (mut best, mut from) = ([0, 0], 0);
    for i in 0..=solid.len() {
        if solid.get(i) != Some(&255) {
            if i - from > (best[1] - best[0]) as usize {
                best = [from as u16, i as u16];
            }
            from = i + 1;
        }
    }
    best
}
/// One colour over another, so many 32nds of it.
pub fn over(top: u16, under: u16, part: u32) -> u16 {
    const APART: u32 = 0x07e0_f81f;
    let wide = |c: u16| (c as u32 | (c as u32) << 16) & APART;
    let mixed = (wide(top) * part + wide(under) * (32 - part)) >> 5 & APART;
    (mixed | mixed >> 16) as u16
}
impl Cut<'_> {
    /// Row `y` of it at the size `tw` * `th` from column `x` on, over what is there. The nearest pixel will do: at its own
    /// size that is the picture itself, and any other it has only while it moves.
    pub fn row(&self, y: usize, x: usize, (tw, th): (usize, usize), to: &mut [u16]) {
        let (w, h) = self.size;
        let line = ((2 * y + 1) * h / (2 * th)).min(h - 1);
        let (colors, solid) = (&self.colors[line * w..][..w], &self.solid[line * w..][..w]);
        let step = (w << 16) / tw;
        let source = |i: usize| step / 2 + i * step;
        // Those columns whose source lies in the span.
        let [from, end] = self.spans[line].map(|at| {
            let at = (at as usize) << 16;
            let first = if at <= step / 2 { 0 } else { (at - step / 2).div_ceil(step) };
            first.clamp(x, x + to.len()) - x
        });
        let all = end.max(from);
        for i in (0..from).chain(all..to.len()) {
            let at = source(x + i) >> 16;
            to[i] = over(colors[at], to[i], (solid[at] as u32 + 4) >> 3);
        }
        let to = &mut to[from..all];
        if to.is_empty() {
        } else if tw == w {
            to.copy_from_slice(&colors[x + from..][..to.len()]);
        } else {
            let mut at = source(x + from);
            for c in to {
                *c = colors[at >> 16];
                at += step;
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn it_takes_its_time_and_no_more() {
        let (a, b) = (Spot::new((0, 0, 100, 50)), Spot::new((200, 80, 60, 90)));
        let mut way = Way::at(a);
        assert!(way.is_there(5) && way.now(5) == a);
        way.to(b, 1000);
        assert_eq!(way.now(1000), a);
        let mut last = a;
        for ms in 1000..1000 + MOVE_MS {
            let s = way.now(ms);
            assert!(s.x >= last.x && s.y >= last.y && s.w <= last.w && s.h >= last.h && s.x <= b.x && s.w >= b.w);
            last = s;
        }
        assert!(way.is_there(1000 + MOVE_MS) && way.now(9999) == b);
    }

    #[test]
    fn it_turns_off_from_where_it_is() {
        let (a, b) = (Spot::new((0, 0, 10, 10)), Spot::new((100, 0, 10, 10)));
        let mut way = Way::at(a);
        way.to(b, 50);
        let half = way.now(100);
        way.to(a, 100);
        assert_eq!(way.now(100), half);
        way.to(a, 120); // the same again changes nothing
        assert!(way.now(100 + MOVE_MS) == a);
    }

    #[test]
    fn a_stretched_picture_keeps_its_parts() {
        let (w, h) = (6, 4);
        let colors: Vec<u16> = (0..w * h).map(|i| if i % w < 3 { 1 } else { 2 }).collect();
        let solid = vec![255; w * h];
        let spans = vec![[0, w as u16]; h];
        let cut = Cut { colors: &colors, solid: &solid, spans: &spans, size: (w, h) };
        for (tw, th) in [(6usize, 4usize), (3, 9), (13, 2), (1, 1)] {
            for y in 0..th {
                let mut to = vec![0u16; tw];
                cut.row(y, 0, (tw, th), &mut to);
                for (i, &c) in to.iter().enumerate() {
                    // A pixel whose middle is right on the edge may be either.
                    let is = ((i * 2 + 1) * w).cmp(&(3 * 2 * tw));
                    assert!(is.is_eq() || c == if is.is_lt() { 1 } else { 2 }, "{tw} {th} {i}");
                }
            }
        }
    }

    #[test]
    fn with_its_solid_part_known_it_looks_the_same() {
        // Corners that are not there, edges that are half there.
        let (w, h) = (40, 9);
        let solid: Vec<u8> = (0..w * h).map(|i| match (i % w).min(w - 1 - i % w) + (i / w).min(3) { 0..=1 => 0, 2 => 90, 3 => 200, _ => 255 }).collect();
        let colors: Vec<u16> = (0..w * h).map(|i| (i * 977) as u16).collect();
        let spans: Vec<[u16; 2]> = solid.chunks(w).map(span).collect();
        let none = vec![[0, 0]; h];
        let (a, b) = (Cut { colors: &colors, solid: &solid, spans: &spans, size: (w, h) }, Cut { colors: &colors, solid: &solid, spans: &none, size: (w, h) });
        for (tw, th) in [(40, 9), (17, 30), (133, 5), (41, 9), (1, 1)] {
            for y in 0..th {
                for (x, n) in [(0, tw), (tw / 3, tw - tw / 3), (tw / 2, 1)] {
                    let (mut one, mut other) = (vec![0x1234u16; n], vec![0x1234u16; n]);
                    a.row(y, x, (tw, th), &mut one);
                    b.row(y, x, (tw, th), &mut other);
                    assert_eq!(one, other, "{tw} {th} {y} {x}");
                }
            }
        }
        // And any part of a row is the same as in the whole of it.
        let (mut whole, mut part) = (vec![0u16; 133], vec![0u16; 50]);
        a.row(2, 0, (133, 5), &mut whole);
        a.row(2, 60, (133, 5), &mut part);
        assert_eq!(&whole[60..110], &part[..]);
    }

    #[test]
    fn the_longest_solid_run_is_found() {
        assert_eq!(span(&[0, 255, 0, 255, 255, 9]), [3, 5]);
        assert_eq!((span(&[255; 4]), span(&[0; 4]), span(&[])), ([0, 4], [0, 0], [0, 0]));
    }

    #[test]
    fn one_colour_over_another() {
        assert!(over(0xffff, 0, 32) == 0xffff && over(0xffff, 0x1234, 0) == 0x1234 && over(0xffff, 0, 16) == 0x7bef);
    }
}
