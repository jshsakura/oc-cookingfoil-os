//! The writing half: learns a model from a set of pictures, then packs each with it.
use crate::{walk, BITS, MAP, SHADES};

pub struct Picture {
    pub w: usize,
    pub h: usize,
    /// One shade a byte.
    pub px: Vec<u8>,
}

type Counts = [u32; SHADES];

fn each_pixel(p: &Picture, mut f: impl FnMut(usize, u8)) {
    let mut i = 0;
    walk(p.w, p.h, |around| {
        let v = p.px[i];
        i += 1;
        f(around, v);
        Some(v)
    })
    .expect("a picture no wider than WIDEST");
}

/// Chances out of 4096, none of them zero, so that any picture can be packed.
fn chances(counts: &[f64; SHADES]) -> [u16; SHADES] {
    let all: f64 = counts.iter().sum::<f64>().max(1.0);
    let room = (1 << BITS) - SHADES as i32;
    let mut out = [0u16; SHADES];
    let mut left = room;
    for v in 0..SHADES {
        let n = (counts[v] / all * room as f64) as i32;
        out[v] = n as u16 + 1;
        left -= n;
    }
    let most = (0..SHADES).max_by_key(|&v| out[v]).unwrap();
    out[most] += left as u16;
    out
}

fn cost(counts: &Counts, guess: &[u16; SHADES]) -> f64 {
    counts.iter().zip(guess).filter(|(c, _)| **c > 0).map(|(&c, &g)| c as f64 * (BITS as f64 - (g as f64).log2())).sum()
}

/// Surroundings that end alike share a guess: at most `guesses` of them (up to 256).
pub fn learn(set: &[Picture], guesses: usize) -> Vec<u8> {
    let mut seen: Vec<Counts> = vec![[0; SHADES]; MAP];
    for p in set {
        each_pixel(p, |around, v| seen[around][v as usize] += 1);
    }
    let mut order: Vec<usize> = (0..MAP).filter(|&i| seen[i].iter().any(|&n| n > 0)).collect();
    order.sort_by_key(|&i| std::cmp::Reverse(seen[i].iter().sum::<u32>()));
    let start = |c: &Counts| chances(&c.map(|n| n as f64));
    let mut table: Vec<[u16; SHADES]> = order.iter().take(guesses).map(|&i| start(&seen[i])).collect();
    if table.is_empty() {
        table.push(chances(&[1.0; SHADES]));
    }
    let mut map = vec![0u8; MAP];
    for _ in 0..40 {
        let mut sums = vec![[0f64; SHADES]; table.len()];
        for &i in &order {
            let best = (0..table.len()).min_by(|&a, &b| cost(&seen[i], &table[a]).total_cmp(&cost(&seen[i], &table[b]))).unwrap();
            map[i] = best as u8;
            for v in 0..SHADES {
                sums[best][v] += seen[i][v] as f64;
            }
        }
        for (t, s) in table.iter_mut().zip(&sums) {
            if s.iter().sum::<f64>() > 0.0 {
                *t = chances(s);
            }
        }
    }
    map.extend(table.iter().flatten().flat_map(|c| c.to_le_bytes()));
    map
}

/// One picture. Whatever bytes follow it, it unpacks the same, so pictures lie end to end.
pub fn pack(model: &[u8], p: &Picture) -> Vec<u8> {
    let (map, table) = model.split_at(MAP);
    // `low` keeps every digit; a carry runs back through those already written.
    let mut out: Vec<u8> = Vec::new();
    let (mut low, mut range) = (0u64, u32::MAX);
    fn carry(out: &mut [u8]) {
        for b in out.iter_mut().rev() {
            *b = b.wrapping_add(1);
            if *b != 0 {
                break;
            }
        }
    }
    each_pixel(p, |around, v| {
        let g = map[around] as usize * SHADES * 2;
        let at = |k: usize| u16::from_le_bytes([table[g + k * 2], table[g + k * 2 + 1]]) as u32;
        let unit = range >> BITS;
        let before: u32 = (0..v as usize).map(at).sum();
        low += (unit * before) as u64;
        range = unit * at(v as usize);
        while range < 1 << 24 {
            if low >> 32 != 0 {
                carry(&mut out);
            }
            out.push((low >> 24) as u8);
            low = low << 8 & 0xffff_ffff;
            range <<= 8;
        }
    });
    // The shortest ending for which every continuation still falls inside the range.
    let high = low + range as u64;
    for bytes in 0..=4u32 {
        let step = 1u64 << (32 - 8 * bytes);
        let v = low.div_ceil(step) * step;
        if v + step <= high {
            if v >> 32 != 0 {
                carry(&mut out);
            }
            for k in 0..bytes {
                out.push((v >> (24 - 8 * k)) as u8);
            }
            break;
        }
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::unpack;

    fn noise(seed: &mut u32) -> u32 {
        *seed ^= *seed << 13;
        *seed ^= *seed >> 17;
        *seed ^= *seed << 5;
        *seed
    }

    fn set() -> Vec<Picture> {
        let mut s = 7;
        (0..300)
            .map(|i| {
                let (w, h) = ((noise(&mut s) % 40) as usize, (noise(&mut s) % 40) as usize);
                let px = (0..w * h).map(|k| if i % 3 == 0 { noise(&mut s) % 16 } else if (k / 5 + i) % 4 < 2 { 0 } else { 15 } as u8).collect();
                Picture { w, h, px }
            })
            .collect()
    }

    #[test]
    fn comes_back_whatever_follows() {
        let set = set();
        let model = learn(&set, 64);
        for (i, p) in set.iter().enumerate() {
            let mut data = pack(&model, p);
            data.extend([[0u8; 6], [255; 6], [0x5a; 6]][i % 3]);
            let mut out = vec![0; p.px.len() / 2 + 1];
            unpack(&model, &data, p.w, p.h, &mut out).unwrap();
            for (k, &v) in p.px.iter().enumerate() {
                assert_eq!(v, if k & 1 == 0 { out[k / 2] >> 4 } else { out[k / 2] & 15 }, "picture {i} pixel {k}");
            }
        }
    }

    #[test]
    fn broken_data_is_refused_or_drawn_wrong_but_never_more() {
        let set = set();
        let model = learn(&set, 64);
        let mut s = 99;
        for _ in 0..3000 {
            let data: Vec<u8> = (0..noise(&mut s) % 90).map(|_| noise(&mut s) as u8).collect();
            let mut bad = model.clone();
            for _ in 0..noise(&mut s) % 40 {
                let at = noise(&mut s) as usize % bad.len();
                bad[at] = noise(&mut s) as u8;
            }
            bad.truncate(bad.len() - (noise(&mut s) % 300) as usize);
            let (w, h) = ((noise(&mut s) % 140) as usize, (noise(&mut s) % 60) as usize);
            let mut out = vec![0; (noise(&mut s) % 4000) as usize];
            let _ = unpack(&bad, &data, w, h, &mut out);
        }
    }
}
