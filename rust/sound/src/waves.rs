//! The curves of aac.rs, worked out while it is compiled: this has no sine of its own on the device.
#![allow(long_running_const_eval)]

const PI: f64 = core::f64::consts::PI;

/// For 0 up to half a turn and a little more.
pub const fn sin(x: f64) -> f64 {
    let x = if x > PI / 2.0 { PI - x } else { x };
    let (mut sum, mut term, mut n) = (x, x, 1.0);
    while n < 24.0 {
        term *= -x * x / ((n + 1.0) * (n + 2.0));
        sum += term;
        n += 2.0;
    }
    sum
}
pub const fn cos(x: f64) -> f64 {
    if x > PI / 2.0 { -sin(x - PI / 2.0) } else { sin(PI / 2.0 - x) }
}

pub const fn root(x: f64) -> f64 {
    if x <= 0.0 {
        return 0.0;
    }
    let (mut r, mut i) = (if x > 1.0 { x } else { 1.0 }, 0);
    while i < 60 {
        r = (r + x / r) / 2.0;
        i += 1;
    }
    r
}

const fn sine<const N: usize>() -> [f32; N] {
    let (mut w, mut i) = ([0.0; N], 0);
    while i < N {
        w[i] = sin(PI / (4 * N) as f64 * (2 * i + 1) as f64) as f32;
        i += 1;
    }
    w
}

/// Kaiser-Bessel-derived.
const fn bessel<const N: usize>(alpha: f64) -> [f32; N] {
    const fn part(i: usize, n: usize, alpha: f64) -> f64 {
        let x = 2.0 * i as f64 / n as f64 - 1.0;
        let q = PI * PI * alpha * alpha * (1.0 - x * x) / 4.0; /* (half the argument) squared */
        let (mut sum, mut term, mut k) = (1.0, 1.0, 1.0);
        while k < 40.0 {
            term *= q / (k * k);
            sum += term;
            k += 1.0;
        }
        sum
    }
    let (mut all, mut i) = (0.0, 0);
    while i <= N {
        all += part(i, N, alpha);
        i += 1;
    }
    let (mut w, mut sum) = ([0.0; N], 0.0);
    i = 0;
    while i < N {
        sum += part(i, N, alpha);
        w[i] = root(sum / all) as f32;
        i += 1;
    }
    w
}

/// The rising half of a window: [the plain one, the other].
pub static LONG: [[f32; 1024]; 2] = [sine(), bessel(4.0)];
pub static SHORT: [[f32; 128]; 2] = [sine(), bessel(6.0)];

/// (cosine, sine) of a turn times (i + ahead) / of.
const fn round<const N: usize>(of: f64, ahead: f64, tall: f64) -> [(f32, f32); N] {
    let (mut t, mut i) = ([(0.0, 0.0); N], 0);
    while i < N {
        let a = 2.0 * PI * (i as f64 + ahead) / of;
        t[i] = ((cos(a) * tall) as f32, (sin(a) * tall) as f32);
        i += 1;
    }
    t
}
/// Of the transform of 512 points; that of 64 takes every eighth.
pub static TURN: [(f32, f32); 256] = round(512.0, 0.0, 1.0);
pub static TWIST_LONG: [(f32, f32); 512] = round(2048.0, 0.125, root(2.0 / 2048.0));
pub static TWIST_SHORT: [(f32, f32); 64] = round(256.0, 0.125, root(2.0 / 256.0));

/// i to the power of 4/3.
pub static POWER: [f32; 1026] = {
    let (mut t, mut i) = ([0.0; 1026], 1);
    while i < 1026 {
        let x = i as f64;
        let (mut r, mut k) = (x, 0);
        while k < 60 {
            r = (2.0 * r + x / (r * r)) / 3.0;
            k += 1;
        }
        t[i] = (x * r) as f32;
        i += 1;
    }
    t
};
/// 2 to the power of i/4.
pub static QUARTER: [f32; 4] = [1.0, 1.189_207_1, core::f32::consts::SQRT_2, 1.681_792_8];

/// What the number of a reflection means, for 3 and for 4 bits; the negative ones from the middle on.
pub static BENT: [[f32; 16]; 2] = [bent(3), bent(4)];
const fn bent(bits: u32) -> [f32; 16] {
    let half = 1 << (bits - 1);
    let (mut t, mut i) = ([0.0; 16], 0);
    while i < 2 * half {
        t[i] = if i < half {
            sin(i as f64 * PI / 2.0 / (half as f64 - 0.5)) as f32
        } else {
            -(sin((2 * half - i) as f64 * PI / 2.0 / (half as f64 + 0.5)) as f32)
        };
        i += 1;
    }
    t
}
