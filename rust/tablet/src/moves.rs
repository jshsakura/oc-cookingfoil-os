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

/// A picture as stills.rs keeps them, colours and behind them how solid each pixel is, at another size for as long as it
/// moves: the nearest pixel will do.
pub fn stretch(from: &[u16], (w, h): (usize, usize), to: &mut [u16], (tw, th): (usize, usize)) {
    let bytes = |px: &[u16]| unsafe { core::slice::from_raw_parts(px.as_ptr().cast::<u8>(), px.len() * 2) };
    let (colors, solid) = (&from[..w * h], bytes(&from[w * h..]));
    let (to_colors, to_solid) = to.split_at_mut(tw * th);
    let to_solid = unsafe { core::slice::from_raw_parts_mut(to_solid.as_mut_ptr().cast::<u8>(), to_solid.len() * 2) };
    let (across, down) = ((w << 16) / tw, (h << 16) / th);
    for y in 0..th {
        let line = ((y * down + down / 2) >> 16) * w;
        let (colors, solid) = (&colors[line..][..w], &solid[line..][..w]);
        let mut at = across / 2;
        for (c, a) in to_colors[y * tw..][..tw].iter_mut().zip(&mut to_solid[y * tw..][..tw]) {
            (*c, *a) = (colors[at >> 16], solid[at >> 16]);
            at += across;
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
        let mut from = vec![0u16; w * h * 3 / 2];
        for i in 0..w * h {
            from[i] = if i % w < 3 { 1 } else { 2 };
        }
        from[w * h..].fill(0xffff);
        for (tw, th) in [(6usize, 4usize), (3, 9), (13, 2), (1, 1)] {
            let mut to = vec![0u16; (tw * th * 3).div_ceil(2) + 1];
            stretch(&from, (w, h), &mut to, (tw, th));
            for (i, &c) in to[..tw * th].iter().enumerate() {
                // A pixel whose middle is right on the edge may be either.
                let is = ((i % tw * 2 + 1) * w).cmp(&(3 * 2 * tw));
                assert!(is.is_eq() || c == if is.is_lt() { 1 } else { 2 }, "{tw} {th} {i}");
            }
        }
    }
}
