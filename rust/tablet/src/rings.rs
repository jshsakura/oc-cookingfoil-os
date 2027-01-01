//! The thin edge of a box with round corners, drawn on its own: LVGL takes half a millisecond for one, and while the home
//! is arranged some fifty of them are on the glass.

use crate::moves::over;

pub const MOST: usize = 24;
/// The corner at the upper left: how much of each pixel the edge covers, in 32nds.
pub struct Corner {
    round: usize,
    wide: usize,
    part: [[u8; MOST]; MOST],
}
impl Corner {
    pub const fn new(round: usize, wide: usize) -> Corner {
        assert!(round <= MOST && wide <= round);
        let mut part = [[0; MOST]; MOST];
        // Sixteen places in every pixel; lengths in eighths of one, from the middle of the corner.
        let (outer, inner) = ((8 * round * 8 * round) as i32, (8 * (round - wide) * 8 * (round - wide)) as i32);
        let mut i = 0;
        while i < round * round * 16 {
            let (at, k) = (i / 16, i % 16);
            let (x, y) = (at % round, at / round);
            let (dx, dy) = ((8 * (round - x) - 2 * (k % 4) - 1) as i32, (8 * (round - y) - 2 * (k / 4) - 1) as i32);
            let far = dx * dx + dy * dy;
            if far <= outer && far > inner {
                part[y][x] += 2;
            }
            i += 1;
        }
        Corner { round, wide, part }
    }
    /// Row `y` of the edge of a box of this size, from column `x` on, over what is there.
    pub fn row(&self, y: usize, x: usize, (w, h): (usize, usize), color: u16, to: &mut [u16]) {
        let y = y.min(h - 1 - y); // the lower half is the upper one turned over
        let end = x + to.len();
        let mut fill = |from: usize, until: usize| {
            let (from, until) = (from.max(x), until.min(end));
            if from < until {
                to[from - x..until - x].fill(color);
            }
        };
        if y >= self.round {
            fill(0, self.wide);
            return fill(w - self.wide, w);
        }
        if y < self.wide {
            fill(self.round, w - self.round);
        }
        for (i, &part) in self.part[y][..self.round].iter().enumerate() {
            for at in [i, w - 1 - i] {
                if part > 0 && (x..end).contains(&at) {
                    to[at - x] = over(color, to[at - x], part as u32);
                }
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn drawn(c: &Corner, size: (usize, usize)) -> Vec<Vec<u16>> {
        (0..size.1)
            .map(|y| {
                let mut row = vec![0; size.0];
                c.row(y, 0, size, 0xffff, &mut row);
                row
            })
            .collect()
    }
    #[test]
    fn it_is_closed_and_the_same_on_every_side() {
        let c = Corner::new(15, 3);
        let (w, h) = (90, 61);
        let px = drawn(&c, (w, h));
        for y in 0..h {
            for x in 0..w {
                assert_eq!(px[y][x], px[h - 1 - y][w - 1 - x]);
                assert_eq!(px[y][x], px[y][w - 1 - x]);
                let inside = (3..w - 3).contains(&x) && (3..h - 3).contains(&y);
                let straight = (15..w - 15).contains(&x) || (15..h - 15).contains(&y);
                if straight {
                    assert_eq!(px[y][x] == 0, inside);
                }
            }
        }
        assert!(px[0][0] == 0 && px[14][14] == 0);
        // On the way from the middle of the corner outwards there is the edge, once.
        assert!((0..15).any(|i| px[i][i] == 0xffff));
    }
    #[test]
    fn a_part_of_a_row_is_as_in_the_whole() {
        let c = Corner::new(14, 1);
        for y in 0..40 {
            let (mut all, mut part) = (vec![7u16; 70], vec![7u16; 23]);
            c.row(y, 0, (70, 40), 0x07e0, &mut all);
            c.row(y, 9, (70, 40), 0x07e0, &mut part);
            assert_eq!(&all[9..32], &part[..]);
        }
    }
}
