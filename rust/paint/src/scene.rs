//! The picture a game stopped at: whole and in the middle, on a soft shade of itself that fills what is left.

use crate::paper::Paper;
use crate::vinyl::{fine, plain};

/// So many patches the soft shade is made of, across and down.
const PATCHES: usize = 6;

fn parts(c: u16) -> [f32; 3] {
    [((c >> 11) << 3) as f32, ((c >> 5 & 63) << 2) as f32, ((c & 31) << 3) as f32]
}

/// `from` is `w` x `h`. `dim` is how much of the light stays, 0 to 1: under keys and words the picture has to stand back.
/// With `whole` it is seen from rim to rim of the box (x, y, w, h) at most; without, it fills the sheet and is cut.
pub fn scene(p: &mut Paper, from: &[u16], w: usize, h: usize, (bx, by, bw, bh): (i32, i32, i32, i32), whole: bool, dim: f32) {
    if w == 0 || h == 0 || from.len() < w * h || bw < 1 || bh < 1 {
        return p.fill(0x0b0b0e);
    }
    // What the picture is like, roughly, from a few dots of each patch.
    let mut soft = [[[0.0f32; 3]; PATCHES]; PATCHES];
    for (j, line) in soft.iter_mut().enumerate() {
        for (i, patch) in line.iter_mut().enumerate() {
            for k in 0..16 {
                let x = (i * w + (k % 4 * 2 + 1) * w / 8) / PATCHES;
                let y = (j * h + (k / 4 * 2 + 1) * h / 8) / PATCHES;
                let c = parts(from[y.min(h - 1) * w + x.min(w - 1)]);
                (0..3).for_each(|n| patch[n] += c[n] / 16.0);
            }
        }
    }
    let by_w = bw as f32 / w as f32;
    let by_h = bh as f32 / h as f32;
    let scale = if whole { by_w.min(by_h) } else { by_w.max(by_h) };
    let (sw, sh) = (w as f32 * scale, h as f32 * scale);
    let (left, top) = (bx as f32 + (bw as f32 - sw) / 2.0, by as f32 + (bh as f32 - sh) / 2.0);
    let (sheet_w, sheet_h) = (p.w, p.h);
    let step = |at: f32, of: usize| {
        let v = (at * PATCHES as f32 / of as f32 - 0.5).clamp(0.0, (PATCHES - 1) as f32);
        let i = (v as usize).min(PATCHES - 2);
        (i, v - i as f32)
    };
    for y in 0..sheet_h {
        let v = (y as f32 + 0.5 - top) / scale;
        let is_row = v >= 0.0 && v < h as f32;
        let (j, fy) = step(y as f32 + 0.5, sheet_h);
        for (x, cell) in p.px[y * sheet_w..(y + 1) * sheet_w].iter_mut().enumerate() {
            let u = (x as f32 + 0.5 - left) / scale;
            if is_row && u >= 0.0 && u < w as f32 {
                let c = from[v as usize * w + u as usize];
                *cell = if dim >= 1.0 { c } else { fine(parts(c).map(|c| c * dim), x, y) };
                continue;
            }
            let (i, fx) = step(x as f32 + 0.5, sheet_w);
            let c = core::array::from_fn(|n| {
                let a = soft[j][i][n] + (soft[j][i + 1][n] - soft[j][i][n]) * fx;
                let b = soft[j + 1][i][n] + (soft[j + 1][i + 1][n] - soft[j + 1][i][n]) * fx;
                (a + (b - a) * fy) * 0.42 * dim.max(0.6)
            });
            *cell = fine(c, x, y);
        }
    }
}

/// A shade that comes up from the foot, for words to stand on.
pub fn foot(p: &mut Paper, tall: usize) {
    let black = plain(0);
    let from = p.h.saturating_sub(tall);
    for y in from..p.h {
        let much = ((y - from) * 26 / tall.max(1)) as u32;
        p.px[y * p.w..(y + 1) * p.w].iter_mut().for_each(|c| *c = crate::vinyl::mix(*c, black, much));
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn it_is_whole_and_in_the_middle() {
        let from = vec![0xffff; 16 * 9];
        let mut px = vec![0x1234; 80 * 80];
        scene(&mut Paper { px: &mut px, w: 80, h: 80 }, &from, 16, 9, (0, 0, 80, 80), true, 1.0);
        let white = px.iter().filter(|c| **c == 0xffff).count();
        assert_eq!(white, 80 * 45);
        assert!(px[40 * 80] == 0xffff && px[40 * 80 + 79] == 0xffff && px[0] != 0xffff && !px.contains(&0x1234));
    }

    #[test]
    fn it_fills_the_sheet_when_it_may_be_cut_and_bears_any_size() {
        for (w, h) in [(160, 144), (1, 1), (256, 240), (320, 170)] {
            let from = vec![0xffff; w * h];
            let mut px = vec![0; 60 * 90];
            scene(&mut Paper { px: &mut px, w: 60, h: 90 }, &from, w, h, (0, 0, 60, 90), false, 1.0);
            assert!(px.iter().all(|c| *c == 0xffff), "{w} {h}");
        }
        // Less than was promised is not read.
        scene(&mut Paper { px: &mut [0; 100], w: 10, h: 10 }, &[0; 5], 4, 4, (0, 0, 10, 10), true, 1.0);
    }
}
