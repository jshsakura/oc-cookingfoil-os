//! Puts tiles of several sizes on a page that is so many wide, each in the first gap it fits in.

const ROWS: usize = 96;

pub struct Shelf {
    across: usize,
    /// A bit for every place of a row that is taken.
    rows: [u8; ROWS],
}

impl Shelf {
    pub fn new(across: usize) -> Self {
        Shelf { across: across.clamp(1, 8), rows: [0; ROWS] }
    }

    /// Column and row of one that is `wide` by `high`. None when the page is full.
    pub fn place(&mut self, wide: usize, high: usize) -> Option<(usize, usize)> {
        let wide = wide.clamp(1, self.across);
        let high = high.max(1);
        for y in 0..=ROWS.checked_sub(high)? {
            for x in 0..=self.across - wide {
                let bits = (((1u16 << wide) - 1) << x) as u8;
                let under = self.rows.get_mut(y..y + high)?;
                if under.iter().all(|r| r & bits == 0) {
                    under.iter_mut().for_each(|r| *r |= bits);
                    return Some((x, y));
                }
            }
        }
        None
    }

    /// How many rows are used.
    #[cfg(test)]
    pub fn tall(&self) -> usize {
        self.rows.iter().rposition(|&r| r != 0).map_or(0, |y| y + 1)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn small_ones_fill_the_gaps_large_ones_leave() {
        let mut s = Shelf::new(4);
        assert_eq!([s.place(2, 1), s.place(1, 1), s.place(2, 1), s.place(1, 1), s.place(2, 2), s.place(1, 1)], [Some((0, 0)), Some((2, 0)), Some((0, 1)), Some((3, 0)), Some((2, 1)), Some((0, 2))]);
        assert_eq!(s.tall(), 3);
    }

    #[test]
    fn nothing_lies_on_another_and_a_full_page_says_so() {
        let mut s = Shelf::new(2);
        let mut seen = std::collections::HashSet::new();
        let mut placed = 0;
        for i in 0..300 {
            let (w, h) = (1 + i % 3, 1 + i % 2);
            let Some((x, y)) = s.place(w, h) else { continue };
            placed += 1;
            for c in (y..y + h).flat_map(|y| (x..x + w.min(2)).map(move |x| (x, y))) {
                assert!(c.0 < 2 && c.1 < ROWS && seen.insert(c), "{c:?}");
            }
        }
        assert!(placed > 60 && s.place(2, 2).is_none());
    }
}
