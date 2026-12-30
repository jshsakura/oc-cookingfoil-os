//! The needle of a radio as a thing with weight: a hand turns it, let go it runs on, and where it comes to rest the
//! nearest station catches it. Places are tenths of a megahertz.

/// One turn of the knob is this many tenths.
pub const TURN: f32 = 40.0;
const FASTEST: f32 = 420.0;
/// Slower than this a station catches it.
const CAUGHT: f32 = 22.0;
/// So close to a station it is heard alone, and so far away not at all.
const CLEAR: f32 = 0.5;
const LOST: f32 = 3.0;

#[derive(Clone, Copy, PartialEq, Debug)]
pub struct Tuner {
    pub at: f32,
    pub speed: f32,
    pub is_held: bool,
    /// It was let go and no station has it yet.
    pub is_loose: bool,
}
#[derive(Clone, Copy, PartialEq, Default, Debug)]
pub struct Told {
    /// It went over a station.
    pub passed: bool,
    /// This one caught it.
    pub caught: Option<usize>,
}

pub fn nearest(spots: &[f32], at: f32) -> Option<usize> {
    let off = |i: &usize| (spots[*i] - at).abs();
    (0..spots.len()).min_by(|a, b| off(a).total_cmp(&off(b)))
}
/// The first and the last place, and a little beyond.
pub fn ends(spots: &[f32]) -> (f32, f32) {
    let (low, high) = spots.iter().fold((880.0f32, 1080.0f32), |(l, h), &s| (l.min(s), h.max(s)));
    (low - 6.0, high + 6.0)
}

impl Tuner {
    pub const NEW: Tuner = Tuner { at: 0.0, speed: 0.0, is_held: false, is_loose: false };

    /// It is turned by hand. `took` is the time since the last word, in seconds.
    pub fn turn(&mut self, by: f32, took: f32, spots: &[f32]) -> Told {
        let (was, (low, high)) = (self.at, ends(spots));
        self.is_held = true;
        self.is_loose = false;
        self.at = (self.at + by).clamp(low, high);
        let speed = (by / took.max(0.004)).clamp(-FASTEST, FASTEST);
        self.speed += (speed - self.speed) * 0.5;
        Told { passed: passed(spots, was, self.at), caught: None }
    }
    /// `rested`: the hand lay still before it went.
    pub fn let_go(&mut self, rested: bool) {
        if rested {
            self.speed = 0.0;
        }
        (self.is_loose, self.is_held) = (self.is_held, false);
    }
    /// `aim`: where it belongs when nobody plays with it.
    pub fn step(&mut self, dt: f32, spots: &[f32], aim: f32) -> Told {
        if self.is_held {
            self.speed *= 1.0 - (dt * 9.0).min(1.0);
            return Told::default();
        }
        if self.is_loose {
            let (was, (low, high)) = (self.at, ends(spots));
            self.at += self.speed * dt;
            self.speed *= 1.0 - (dt * 2.1).min(1.0);
            if self.at < low || self.at > high {
                (self.at, self.speed) = (self.at.clamp(low, high), -self.speed * 0.35);
            }
            let is_slow = self.speed.abs() < CAUGHT;
            self.is_loose = !is_slow;
            return Told { passed: passed(spots, was, self.at), caught: if is_slow { nearest(spots, self.at) } else { None } };
        }
        // A spring that swings over once, a hair.
        self.speed += ((aim - self.at) * 130.0 - self.speed * 17.0) * dt.min(0.04);
        self.at += self.speed * dt.min(0.04);
        if (aim - self.at).abs() < 0.02 && self.speed.abs() < 0.3 {
            (self.at, self.speed) = (aim, 0.0);
        }
        Told::default()
    }
    /// How much of what one hears is the empty place, 0 to 100, when `tuned` is what is being received.
    pub fn off(&self, tuned: f32) -> i32 {
        if !self.is_held && !self.is_loose {
            return 0;
        }
        ((((self.at - tuned).abs() - CLEAR) / (LOST - CLEAR)).clamp(0.0, 1.0) * 100.0) as i32
    }
}
fn passed(spots: &[f32], from: f32, to: f32) -> bool {
    from != to && spots.iter().any(|&s| (from < s) != (to < s))
}

#[cfg(test)]
mod tests {
    use super::*;

    const SPOTS: [f32; 5] = [891.0, 931.0, 939.0, 1077.0, 1090.0];

    fn run(t: &mut Tuner, aim: f32) -> (Option<usize>, u32) {
        let (mut caught, mut passes) = (None, 0);
        for _ in 0..400 {
            let told = t.step(0.03, &SPOTS, caught.map_or(aim, |i: usize| SPOTS[i]));
            caught = told.caught.or(caught);
            passes += told.passed as u32;
        }
        (caught, passes)
    }

    #[test]
    fn let_go_at_rest_the_nearest_catches_it() {
        let mut t = Tuner { at: 931.0, ..Tuner::NEW };
        assert!(!t.turn(5.0, 0.05, &SPOTS).passed);
        t.let_go(true);
        assert_eq!(run(&mut t, 931.0), (Some(2), 0));
        assert_eq!((t.at, t.speed), (939.0, 0.0));
    }

    #[test]
    fn thrown_it_passes_stations_and_stays_on_the_dial() {
        let mut t = Tuner { at: 891.0, ..Tuner::NEW };
        for _ in 0..6 {
            t.turn(9.0, 0.02, &SPOTS);
        }
        t.let_go(false);
        let (caught, passes) = run(&mut t, 891.0);
        assert!(caught.is_some_and(|i| i >= 3) && passes > 0, "{caught:?} {passes}");
        t.turn(9999.0, 0.01, &SPOTS);
        assert_eq!(t.at, ends(&SPOTS).1);
        t.let_go(false);
        assert!(run(&mut t, 0.0).0.is_some());
    }

    #[test]
    fn beside_a_station_it_hisses() {
        let mut t = Tuner { at: 931.0, ..Tuner::NEW };
        assert_eq!(t.off(931.0), 0);
        t.turn(1.75, 0.1, &SPOTS);
        assert_eq!(t.off(931.0), 50);
        t.turn(6.0, 0.1, &SPOTS);
        assert_eq!(t.off(931.0), 100);
        t.let_go(true);
        t.step(0.03, &SPOTS, 931.0);
        assert_eq!(t.off(931.0), 0);
    }
}
