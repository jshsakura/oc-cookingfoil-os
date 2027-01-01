//! A picture that was on the glass, drawn larger or smaller about one point. LVGL takes a third of a second to draw
//! the whole board at another size, so while it draws together this shows what was there instead. It takes the
//! nearest pixel: nobody sees more while it moves, and what it comes to rest as is drawn anew.

/// As large as it was.
pub const ONE: i32 = 256;

#[derive(Clone, Copy)]
pub struct Picture<'a> {
    pub px: &'a [u16],
    pub w: usize,
    pub h: usize,
    /// The point that stays where it is.
    pub middle: (i32, i32),
    /// What is seen beside it.
    pub paper: u16,
}

/// Where in the picture row or column `i` comes from, in 65536ths, and how far on the next one is.
fn source(middle: i32, scale: i32) -> (i64, i64) {
    let step = ((ONE as i64) << 16) / scale as i64;
    // From the middle of a pixel to the middle of a pixel.
    (((middle as i64) << 16) - middle as i64 * step + (step - 65536) / 2, step)
}
/// Those of `0..n` whose source lies in the picture.
fn seen(n: usize, first: i64, step: i64) -> (usize, usize) {
    let end = (n as i64) << 16;
    let from = if first >= 0 { 0 } else { (-first + step - 1) / step };
    let to = if first >= end { 0 } else { (end - first + step - 1) / step };
    let from = from.min(n as i64) as usize;
    (from, (to.min(n as i64) as usize).max(from))
}

impl Picture<'_> {
    /// Row `y` of it at this size.
    pub fn row(&self, y: usize, scale: i32, to: &mut [u16]) {
        let (first, step) = source(self.middle.1, scale);
        let at = first + y as i64 * step;
        if at < 0 || at >> 16 >= self.h as i64 {
            return to.fill(self.paper);
        }
        let line = &self.px[(at >> 16) as usize * self.w..][..self.w];
        let (first, step) = source(self.middle.0, scale);
        let (from, end) = seen(self.w, first, step);
        to[..from].fill(self.paper);
        to[end..].fill(self.paper);
        let (mut at, step) = ((first + from as i64 * step) as u32, step as u32);
        for c in &mut to[from..end] {
            *c = line[(at >> 16) as usize];
            at = at.wrapping_add(step);
        }
    }
}

/// A picture as LVGL draws one for keeps, every pixel 0xAARRGGBB, brought to another size: its colours in 565, and
/// apart from them how solid each pixel is. Every pixel is mixed of the four it lies between. This is its row `y`.
pub fn shrink(px: &[u32], (w, h): (usize, usize), to: &mut [u16], solid: &mut [u8], (tw, th): (usize, usize), y: usize) {
    // From the middle of a pixel to the middle of a pixel, in 256ths.
    let source = |i: usize, n: usize, all: usize| {
        let at = (((2 * i + 1) * all * 128 / n) as i32 - 128).clamp(0, (all as i32 - 1) * 256) as usize;
        (at >> 8, (at >> 8).max(((at >> 8) + 1).min(all - 1)), (at & 255) as u32)
    };
    let (y0, y1, down) = source(y, th, h);
    let (one, other) = (&px[y0 * w..][..w], &px[y1 * w..][..w]);
    for x in 0..tw {
        let (x0, x1, right) = source(x, tw, w);
        let mix = [
            (one[x0], (256 - right) * (256 - down)),
            (one[x1], right * (256 - down)),
            (other[x0], (256 - right) * down),
            (other[x1], right * down),
        ];
        // What is not solid has no colour of its own to add.
        let (mut a, mut sum) = (0u32, [0u32; 3]);
        for (p, part) in mix {
            let own = (p >> 24) * part >> 8; // at most 255 * 256
            a += own;
            for (s, shift) in sum.iter_mut().zip([16, 8, 0]) {
                *s += (p >> shift & 255) * own;
            }
        }
        let [r, g, b] = sum.map(|s| if a == 0 { 0 } else { (s / a).min(255) });
        to[x] = ((r >> 3) << 11 | (g >> 2) << 5 | b >> 3) as u16;
        solid[x] = ((a + 128) >> 8).min(255) as u8;
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    const PAPER: u16 = 9999;
    fn shrunk(px: &[u32], size: (usize, usize), (tw, th): (usize, usize)) -> (Vec<u16>, Vec<u8>) {
        let (mut to, mut solid) = (vec![0u16; tw * th], vec![0u8; tw * th]);
        for (y, (to, solid)) in to.chunks_mut(tw).zip(solid.chunks_mut(tw)).enumerate() {
            shrink(px, size, to, solid, (tw, th), y);
        }
        (to, solid)
    }
    fn drawn(w: usize, h: usize, middle: (i32, i32), scale: i32) -> Vec<u16> {
        let px: Vec<u16> = (0..w * h).map(|i| i as u16 % 9000).collect();
        let p = Picture { px: &px, w, h, middle, paper: PAPER };
        let mut out = vec![0; w * h];
        for (y, row) in out.chunks_mut(w).enumerate() {
            p.row(y, scale, row);
        }
        out
    }
    #[test]
    fn as_large_as_it_was_it_is_the_same() {
        assert_eq!(drawn(40, 30, (13, 9), ONE), (0..1200).collect::<Vec<u16>>());
    }
    #[test]
    fn smaller_it_has_paper_on_all_sides() {
        let out = drawn(100, 100, (50, 50), ONE / 2);
        let inked = |i: usize| out[i] != PAPER;
        let columns = (0..100).filter(|&x| inked(50 * 100 + x)).count();
        let rows = (0..100).filter(|&y| inked(y * 100 + 50)).count();
        assert_eq!((columns, rows), (50, 50));
        assert!(!inked(0) && !inked(9999) && inked(50 * 100 + 25) && !inked(50 * 100 + 24));
    }
    #[test]
    fn every_size_and_middle_stays_inside() {
        for scale in 200..330 {
            for middle in [(0, 0), (911, 299), (456, 300), (-5, 700)] {
                drawn(912, 60, middle, scale);
            }
        }
    }
    #[test]
    fn larger_it_leaves_no_paper() {
        assert!(!drawn(120, 80, (60, 40), 272).contains(&PAPER));
    }
    #[test]
    fn shrunk_a_plain_picture_stays_plain_and_solid() {
        let (to, solid) = shrunk(&[0xffff_ffff; 100 * 50], (100, 50), (86, 43));
        assert!(to.iter().all(|&c| c == 0xffff) && solid.iter().all(|&a| a == 255));
    }
    #[test]
    fn what_is_not_there_does_not_darken_the_edge() {
        // Left half white, right half nothing.
        let px: Vec<u32> = (0..40 * 40).map(|i| if i % 40 < 20 { 0xffff_ffff } else { 0 }).collect();
        let (to, solid) = shrunk(&px, (40, 40), (33, 33));
        assert!(to.iter().zip(&solid).all(|(&c, &a)| a == 0 || c == 0xffff));
        assert!(solid[0] == 255 && solid[32] == 0 && solid.iter().any(|&a| a > 0 && a < 255));
    }
}
