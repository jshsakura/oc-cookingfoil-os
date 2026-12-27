//! How one screen gives way to the next: it opens in a circle from where the finger was, without anything
//! running ahead of it, and is done before one waits for it.
//!
//! The new screen is drawn once, unseen. Every cell of the glass has the moment at which it opens, so a
//! step only copies the cells whose moment has come.

pub const CELL: usize = 4;
pub const ACROSS: usize = 1024 / CELL;
pub const DOWN: usize = 600 / CELL;
const CELLS: usize = ACROSS * DOWN;
/// The last moment. Zero is open from the start.
const LAST: f32 = 235.0;
const OPEN_MS: u32 = 260;
const CLOSE_MS: u32 = 200;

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

pub struct Reveal {
    when: [u8; CELLS],
    /// Up to which moment it is open, and whether it runs at all.
    open: i32,
    pub running: bool,
    ms: u32,
}

impl Reveal {
    #[cfg(test)]
    const NEW: Reveal = Reveal { when: [0; CELLS], open: -1, running: false, ms: OPEN_MS };

    /// `side` is where the page begins: the rail before it is there at once.
    pub fn begin(&mut self, fx: i32, fy: i32, side: i32, closing: bool) {
        let (w, h) = ((ACROSS * CELL) as f32, (DOWN * CELL) as f32);
        let (fx, fy) = (fx as f32, fy as f32);
        let (a, b) = (fx.max(w - fx), fy.max(h - fy));
        let far = root(a * a + b * b);
        for (at, when) in self.when.iter_mut().enumerate() {
            let (x, y) = ((at % ACROSS * CELL + CELL / 2) as f32, (at / ACROSS * CELL + CELL / 2) as f32);
            *when = if x < side as f32 {
                0
            } else {
                let m = (root((x - fx) * (x - fx) + (y - fy) * (y - fy)) / far).clamp(0.0, 1.0);
                1 + (if closing { 1.0 - m } else { m } * (LAST - 1.0)) as u8
            };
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
        for (row, cells) in self.when.chunks_exact(ACROSS).enumerate() {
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
                show(f, row, ACROSS - f);
            }
        }
        self.open = now;
        self.running = !done;
    }

    /// The cells of a row that are open already, as runs.
    pub fn opened(&self, row: usize, first: usize, last: usize, mut show: impl FnMut(usize, usize)) {
        let mut from = None;
        for at in first..=last {
            let open = self.when.get(row * ACROSS + at).is_some_and(|&w| w as i32 <= self.open);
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
    unsafe extern "C" fn foil_reveal_begin(r: *mut Reveal, x: i32, y: i32, side: i32, closing: bool) {
        (*r).begin(x, y, side, closing);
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
        for row in y1 as usize / CELL..=(y2 as usize / CELL).min(DOWN - 1) {
            (*r).opened(row, x1 as usize / CELL, (x2 as usize / CELL).min(ACROSS - 1), |x, n| {
                paint(ctx, (x * CELL) as i32, (row * CELL) as i32, (n * CELL) as i32, CELL as i32)
            });
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// The rail is left of this and changes at once.
    const SIDE: i32 = 92;

    #[test]
    fn it_ends_with_the_new_screen_and_copies_nothing_twice() {
        for closing in [false, true] {
            let mut r = Box::new(Reveal::NEW);
            r.begin(300, 420, SIDE, closing);
            let mut new = vec![0; CELLS];
            for ms in (0..=300).step_by(12) {
                r.step(ms, |x, y, n| new[y * ACROSS + x..][..n].iter_mut().for_each(|c| *c += 1));
            }
            assert!(!r.running && new.iter().all(|&n| n == 1));
        }
    }

    #[test]
    fn it_opens_where_the_finger_was() {
        let mut r = Box::new(Reveal::NEW);
        r.begin(600, 200, SIDE, false);
        let at = |x: usize, y: usize| r.when[y / CELL * ACROSS + x / CELL];
        assert!(at(600, 200) < 12 && at(1000, 520) > 120);
        assert_eq!(at(40, 560), 0);
    }

    #[test]
    fn what_changes_meanwhile_is_shown_only_where_it_is_open() {
        let mut r = Box::new(Reveal::NEW);
        r.begin(600, 300, SIDE, false);
        r.step(30, |_, _, _| {});
        let mut runs = vec![];
        r.opened(75, 0, ACROSS - 1, |x, n| runs.push((x, n)));
        // The rail, and the circle about the finger.
        assert_eq!(runs.len(), 2);
        assert_eq!(runs[0], (0, SIDE as usize / CELL));
        assert!(runs[1].0 < 150 && runs[1].0 + runs[1].1 > 150);
    }
}
