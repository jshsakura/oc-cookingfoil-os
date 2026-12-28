//! How one screen gives way to the next: it grows out of what was pressed, as a card grows to a page, and draws
//! together there again on the way back.
//!
//! The new screen is drawn once, unseen. Every cell of the glass has the moment at which it opens, so a
//! step only copies the cells whose moment has come.

pub const CELL: usize = 4;
/// As many as the glass has, whichever way it stands.
const CELLS: usize = (1024 / CELL) * (600 / CELL);
/// The last moment. Zero is open from the start.
const LAST: f32 = 235.0;
const OPEN_MS: u32 = 340;
const CLOSE_MS: u32 = 260;

fn root(v: f32) -> f32 {
    if v <= 0.0 {
        return 0.0;
    }
    // Two steps from a good first guess are within a tenth of a percent.
    let mut r = f32::from_bits((v.to_bits() >> 1) + 0x1fbd_1df5);
    r = 0.5 * (r + v / r);
    0.5 * (r + v / r)
}
/// Fast at first and softly at rest.
fn ease(t: f32) -> f32 {
    let left = 1.0 - t;
    1.0 - left * left * left
}

/// As port_box_t in core/port.h.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Box {
    pub x1: i32,
    pub y1: i32,
    pub x2: i32,
    pub y2: i32,
}

pub struct Reveal {
    when: [u8; CELLS],
    /// Cells in a row.
    across: usize,
    /// Up to which moment it is open, and whether it runs at all.
    open: i32,
    pub running: bool,
    ms: u32,
}

impl Reveal {
    #[cfg(test)]
    const NEW: Reveal = Reveal { when: [0; CELLS], across: 1024 / CELL, open: -1, running: false, ms: OPEN_MS };

    /// The card grows from `from` to `to` on a glass `wide` pixels wide; what lies outside `to` is there at once.
    pub fn begin(&mut self, wide: usize, from: Box, to: Box, closing: bool) {
        self.across = (wide / CELL).clamp(1, CELLS);
        // How far it has grown when a side of it has come as far as this.
        let reach = |at: f32, from: f32, to: f32| if (at - from) * (to - from) <= 0.0 { 0.0 } else { (at - from) / (to - from) };
        let far = |v: i32| v as f32;
        for (row, cells) in self.when.chunks_exact_mut(self.across).enumerate() {
            let y = (row * CELL + CELL / 2) as f32;
            let my = reach(y, far(from.y1), far(to.y1)).max(reach(y, far(from.y2), far(to.y2)));
            for (at, when) in cells.iter_mut().enumerate() {
                let x = (at * CELL + CELL / 2) as f32;
                if x < far(to.x1) || x >= far(to.x2) || y < far(to.y1) || y >= far(to.y2) {
                    *when = 0;
                    continue;
                }
                let mx = reach(x, far(from.x1), far(to.x1)).max(reach(x, far(from.x2), far(to.x2)));
                // Near a corner both sides count, so that the corners are round.
                let eighth = |v: f32| { let v = v * v; let v = v * v; v * v };
                let m = if mx < 0.7 * my { my } else if my < 0.7 * mx { mx } else { root(root(root(eighth(mx) + eighth(my)))) };
                let m = m.clamp(0.0, 1.0);
                *when = 1 + (if closing { 1.0 - m } else { m } * (LAST - 1.0)) as u8;
            }
        }
        self.open = -1;
        self.running = true;
        self.ms = if closing { CLOSE_MS } else { OPEN_MS };
    }

    /// What opens until `ms` after it began, as runs of cells: (first cell, row of cells, how many).
    pub fn step(&mut self, ms: u32, mut show: impl FnMut(usize, usize, usize)) {
        if !self.running {
            return;
        }
        let done = ms >= self.ms;
        let was = self.open;
        let now = if done { 255 } else { (ease(ms as f32 / self.ms as f32) * LAST) as i32 };
        for (row, cells) in self.when.chunks_exact(self.across).enumerate() {
            let mut from = None;
            for (at, &when) in cells.iter().enumerate() {
                match ((was + 1..=now).contains(&(when as i32)), from) {
                    (true, None) => from = Some(at),
                    (false, Some(f)) => {
                        show(f, row, at - f);
                        from = None;
                    }
                    _ => {}
                }
            }
            if let Some(f) = from {
                show(f, row, self.across - f);
            }
        }
        self.open = now;
        self.running = !done;
    }

    /// The cells of a row that are open already, as runs.
    pub fn opened(&self, row: usize, first: usize, last: usize, mut show: impl FnMut(usize, usize)) {
        let mut from = None;
        for at in first..=last {
            let open = self.when.get(row * self.across + at).is_some_and(|&w| w as i32 <= self.open);
            match (open, from) {
                (true, None) => from = Some(at),
                (false, Some(f)) => {
                    show(f, at - f);
                    from = None;
                }
                _ => {}
            }
        }
        if let Some(f) = from {
            show(f, last + 1 - f);
        }
    }
}

#[cfg(not(test))]
mod door {
    use super::*;
    use core::ffi::c_void;

    /// Called with (context, x, y, width, height), in pixels.
    type Paint = unsafe extern "C" fn(*mut c_void, i32, i32, i32, i32);

    #[no_mangle]
    extern "C" fn foil_reveal_size() -> usize {
        core::mem::size_of::<Reveal>()
    }
    /// # Safety
    /// `r` is foil_reveal_size() bytes, all zero the first time.
    #[no_mangle]
    unsafe extern "C" fn foil_reveal_begin(r: *mut Reveal, from: *const Box, to: *const Box, closing: bool) {
        (*r).begin(crate::lv::screen_size().0 as usize, *from, *to, closing);
    }
    /// True while there is more to come.
    /// # Safety
    /// As above.
    #[no_mangle]
    unsafe extern "C" fn foil_reveal_step(r: *mut Reveal, ms: u32, paint: Paint, ctx: *mut c_void) -> bool {
        (*r).step(ms, |x, y, n| paint(ctx, (x * CELL) as i32, (y * CELL) as i32, (n * CELL) as i32, CELL as i32));
        (*r).running
    }
    /// What of this rectangle is open already.
    /// # Safety
    /// As above.
    #[no_mangle]
    unsafe extern "C" fn foil_reveal_open(r: *const Reveal, x1: i32, y1: i32, x2: i32, y2: i32, paint: Paint, ctx: *mut c_void) {
        for row in y1 as usize / CELL..=(y2 as usize / CELL).min(CELLS / (*r).across.max(1) - 1) {
            (*r).opened(row, x1 as usize / CELL, (x2 as usize / CELL).min((*r).across - 1), |x, n| {
                paint(ctx, (x * CELL) as i32, (row * CELL) as i32, (n * CELL) as i32, CELL as i32)
            });
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// The dock is left of this and changes at once.
    const PAGE: Box = Box { x1: 100, y1: 0, x2: 1024, y2: 600 };
    const WIDE: usize = 1024 / CELL;
    const CARD: Box = Box { x1: 600, y1: 200, x2: 800, y2: 400 };
    fn new() -> std::boxed::Box<Reveal> {
        std::boxed::Box::new(Reveal::NEW)
    }
    fn at(r: &Reveal, x: usize, y: usize) -> u8 {
        r.when[y / CELL * WIDE + x / CELL]
    }

    #[test]
    fn it_ends_with_the_new_screen_and_copies_nothing_twice() {
        for closing in [false, true] {
            let mut r = new();
            r.begin(1024, CARD, PAGE, closing);
            let mut new = vec![0; CELLS];
            for ms in (0..=360).step_by(12) {
                r.step(ms, |x, y, n| new[y * WIDE + x..][..n].iter_mut().for_each(|c| *c += 1));
            }
            assert!(!r.running && new.iter().all(|&n| n == 1));
        }
    }

    #[test]
    fn it_grows_out_of_the_card() {
        let mut r = new();
        r.begin(1024, CARD, PAGE, false);
        // All of the card at once, then every side in proportion to the way it has to go.
        assert!(at(&r, 604, 204) <= 1 && at(&r, 790, 390) <= 1);
        assert!(at(&r, 1016, 300) > 220 && at(&r, 104, 300) > 220 && at(&r, 700, 4) > 220);
        assert!(at(&r, 350, 300).abs_diff(at(&r, 912, 300)) < 8);
        assert_eq!(at(&r, 40, 560), 0);
        r.begin(1024, CARD, PAGE, true);
        assert!(at(&r, 700, 300) > 230 && at(&r, 1016, 300) < 12);
    }

    #[test]
    fn what_changes_meanwhile_is_shown_only_where_it_is_open() {
        let mut r = new();
        r.begin(1024, CARD, PAGE, false);
        r.step(30, |_, _, _| {});
        let mut runs = vec![];
        r.opened(75, 0, WIDE - 1, |x, n| runs.push((x, n)));
        // The dock, and the card with what it has grown.
        assert_eq!(runs.len(), 2);
        assert_eq!(runs[0], (0, 100 / CELL));
        assert!(runs[1].0 <= 150 && runs[1].0 + runs[1].1 >= 200);
    }
}
