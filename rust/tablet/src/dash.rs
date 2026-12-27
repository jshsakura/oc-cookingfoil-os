//! What stands where on the board: widgets on a grid of cells, put there and drawn to any size by the
//! person. Only the arithmetic and the text of the file. The grid is one number with a bit for every
//! cell, so asking whether a place is free is a single comparison.

pub const COLS: u8 = 8;
pub const ROWS: u8 = 5;
pub const MAX: usize = COLS as usize * ROWS as usize;
/// The longest the file can be.
pub const TEXT_MAX: usize = HEAD.len() + MAX * 24;
/// The file always has this line, so that an emptied page is not taken for a new device.
const HEAD: &[u8] = b"dash 4\n";

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
#[repr(u8)]
pub enum Kind {
    Resume, Games, Clock, Weather, Storage, Hub, Download, Chat, Store, Saves, Apps,
    Note, Todo, Timer, Days, Music, News, Fresh, Best, World, Today, Gauges,
    Dial, Moon, Graph, Year, Quick, Library, Wall, Alarm, Dice, Light, Calc,
    Pomo, Watch, Record, Term, Flip, Ring, Binary, Date, Week, Hours, Weekend,
    Feels, Humid, Wind, Rain, Wear, Cover, Press, Poster, Recent, Battery, Signal,
    Sound, Bright, Theme, Fortune, Coin, Counter, Breath, Life, Stars, Eyes, Fish,
    Bars,
}
use Kind::*;

pub const KINDS: [Kind; 67] = [
    Resume, Games, Clock, Weather, Storage, Hub, Download, Chat, Store, Saves, Apps,
    Note, Todo, Timer, Days, Music, News, Fresh, Best, World, Today, Gauges,
    Dial, Moon, Graph, Year, Quick, Library, Wall, Alarm, Dice, Light, Calc,
    Pomo, Watch, Record, Term, Flip, Ring, Binary, Date, Week, Hours, Weekend,
    Feels, Humid, Wind, Rain, Wear, Cover, Press, Poster, Recent, Battery, Signal,
    Sound, Bright, Theme, Fortune, Coin, Counter, Breath, Life, Stars, Eyes, Fish,
    Bars,
];

impl Kind {
    /// The smallest it still says something at.
    pub const fn least(self) -> (u8, u8) {
        match self {
            Resume | Fresh | Best | Todo | Days | Library | Wall | World | Recent | Press | Year => (2, 2),
            Music | News | Weather | Storage | Hub | Download | Graph | Gauges | Week | Hours | Fortune | Quick | Bars => (2, 1),
            _ => (1, 1),
        }
    }

    /// How large it is when there is room.
    pub const fn start(self) -> (u8, u8) {
        match self {
            Resume => (4, 3),
            Games | Best | Graph | Year | Gauges | Quick | Fish | Press => (3, 2),
            Fortune | Week | Hours | News => (3, 1),
            Fresh | Music | Weather | Clock | Note | Todo | Days | Today | Dial | Moon | Library | Wall | World | Ring | Date
            | Humid | Wind | Cover | Poster | Recent | Life | Eyes | Breath | Flip | Timer => (2, 2),
            Sound | Bright => (1, 2),
            Bars | Storage | Hub | Download | Feels | Rain | Wear | Weekend | Battery | Binary => (2, 1),
            _ => (1, 1),
        }
    }

    /// Its name in the file.
    const fn name(self) -> &'static str {
        match self {
            Resume => "resume",
            Games => "games",
            Clock => "clock",
            Weather => "weather",
            Storage => "storage",
            Hub => "hub",
            Download => "download",
            Chat => "chat",
            Store => "store",
            Saves => "saves",
            Apps => "apps",
            Note => "note",
            Todo => "todo",
            Timer => "timer",
            Days => "days",
            Music => "music",
            News => "news",
            Fresh => "fresh",
            Best => "best",
            World => "world",
            Today => "today",
            Gauges => "gauges",
            Dial => "dial",
            Moon => "moon",
            Graph => "graph",
            Year => "year",
            Quick => "quick",
            Library => "library",
            Wall => "wall",
            Alarm => "alarm",
            Dice => "dice",
            Light => "light",
            Calc => "calc",
            Pomo => "pomo",
            Watch => "watch",
            Record => "record",
            Term => "term",
            Flip => "flip",
            Ring => "ring",
            Binary => "binary",
            Date => "date",
            Week => "week",
            Hours => "hours",
            Weekend => "weekend",
            Feels => "feels",
            Humid => "humid",
            Wind => "wind",
            Rain => "rain",
            Wear => "wear",
            Cover => "cover",
            Press => "press",
            Poster => "poster",
            Recent => "recent",
            Battery => "battery",
            Signal => "signal",
            Sound => "sound",
            Bright => "bright",
            Theme => "theme",
            Fortune => "fortune",
            Coin => "coin",
            Counter => "counter",
            Breath => "breath",
            Life => "life",
            Stars => "stars",
            Eyes => "eyes",
            Fish => "fish",
            Bars => "bars",
        }
    }
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub struct Item {
    pub kind: Kind,
    pub x: u8,
    pub y: u8,
    pub w: u8,
    pub h: u8,
}

const fn item(kind: Kind, x: u8, y: u8, w: u8, h: u8) -> Item {
    Item { kind, x, y, w, h }
}

impl Item {
    fn inside(&self) -> bool {
        self.w >= 1 && self.h >= 1 && self.x < COLS && self.y < ROWS && self.w <= COLS - self.x && self.h <= ROWS - self.y
    }

    /// The cells under it. Only for one that is inside the grid.
    fn cells(&self) -> u64 {
        let row = ((1u64 << self.w) - 1) << self.x;
        (self.y..self.y + self.h).fold(0, |all, y| all | row << (y * COLS))
    }
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub struct Dash {
    count: u8,
    item: [Item; MAX],
}

const NOTHING: Item = item(Resume, 0, 0, 0, 0);

/// What stands there before anybody arranged it: every cell is used.
static START: [Item; 10] = [
    item(Resume, 0, 0, 4, 3), item(Clock, 4, 0, 2, 2), item(Weather, 6, 0, 2, 2), item(Music, 0, 3, 4, 2), item(Fresh, 4, 2, 2, 2),
    item(Bright, 6, 2, 1, 2), item(Sound, 7, 2, 1, 2), item(Todo, 4, 4, 2, 1), item(Games, 6, 4, 1, 1), item(Chat, 7, 4, 1, 1),
];

impl Dash {
    pub const EMPTY: Dash = Dash { count: 0, item: [NOTHING; MAX] };

    pub fn first() -> Dash {
        let mut d = Dash::EMPTY;
        for &it in &START {
            d.push(it);
        }
        d
    }

    pub fn items(&self) -> &[Item] {
        self.item.get(..self.count as usize).unwrap_or(&[])
    }

    pub fn has(&self, kind: Kind) -> bool {
        self.items().iter().any(|it| it.kind == kind)
    }

    /// False, and nothing changes, when there is no room. What is in the way goes to the nearest free place,
    /// smaller if it must.
    pub fn shift(&mut self, i: usize, x: i32, y: i32) -> bool {
        let Some(&it) = self.items().get(i) else { return false };
        let x = x.clamp(0, (COLS - it.w) as i32) as u8;
        let y = y.clamp(0, (ROWS - it.h) as i32) as u8;
        self.put(i, Item { x, y, ..it })
    }

    /// What it would be if its corner were drawn to be (w, h) cells away.
    pub fn stretched(&self, i: usize, w: i32, h: i32) -> Option<Item> {
        let &it = self.items().get(i)?;
        let held = |v: i32, least: u8, most: u8| v.clamp(least.min(most) as i32, most as i32) as u8;
        let (w0, h0) = it.kind.least();
        Some(Item { w: held(w, w0, COLS - it.x), h: held(h, h0, ROWS - it.y), ..it })
    }

    /// To any size. The others make way as they do for one that is moved.
    pub fn resize(&mut self, i: usize, w: i32, h: i32) -> bool {
        self.stretched(i, w, h).is_some_and(|it| self.put(i, it))
    }

    /// In a free place, else where the others have to change least to make room.
    pub fn add(&mut self, kind: Kind) -> bool {
        if self.has(kind) || self.items().len() == MAX {
            return false;
        }
        let ((w, h), (w0, h0)) = (kind.start(), kind.least());
        if let Some(it) = settle(item(kind, 0, 0, w, h), self.taken()) {
            return self.push(it);
        }
        let mut best: Option<(usize, Dash)> = None;
        for (x, y) in (0..=ROWS - h0).rev().flat_map(|y| (0..=COLS - w0).rev().map(move |x| (x, y))) {
            let mut next = *self;
            let at = item(kind, x, y, w0, h0);
            if !next.push(at) || !next.put(self.items().len(), at) {
                continue;
            }
            let same = next.items().iter().filter(|it| self.items().contains(it)).count();
            if best.as_ref().is_none_or(|b| same > b.0) {
                best = Some((same, next));
            }
        }
        best.is_some_and(|(_, next)| {
            *self = next;
            true
        })
    }

    /// No hole stays: whoever stands beside one grows into it, the smallest first. Not `held`, which is under a finger.
    pub fn fill(&mut self, held: Option<usize>) {
        let count = self.count as usize;
        while let Some((i, wider)) = {
            let taken = self.taken();
            let of = self.items().iter().enumerate().filter(|&(i, _)| Some(i) != held);
            of.filter_map(|(i, it)| Some((i, it.w * it.h, wider(it, taken & !it.cells())?))).min_by_key(|&(_, size, _)| size).map(|(i, _, w)| (i, w))
        } {
            if let Some(at) = self.item.get_mut(..count).and_then(|all| all.get_mut(i)) {
                *at = wider;
            }
        }
    }

    pub fn remove(&mut self, i: usize) {
        let count = self.count as usize;
        if i >= count {
            return;
        }
        if let Some(rest) = self.item.get_mut(i..count) {
            rest.rotate_left(1);
        }
        self.count -= 1;
    }

    /// What of the file makes sense, each kind once.
    /// None for a file of another kind of board.
    pub fn read(text: &[u8]) -> Option<Dash> {
        if !text.starts_with(HEAD) {
            return None;
        }
        let mut d = Dash::EMPTY;
        for line in text.split(|&b| b == b'\n') {
            let Some(it) = parse(line) else { continue };
            if it.inside() && it.cells() & d.taken() == 0 && !d.has(it.kind) {
                d.push(it);
            }
        }
        Some(d)
    }

    /// The text of the file, and how long it is.
    pub fn write(&self) -> ([u8; TEXT_MAX], usize) {
        let mut out = [0; TEXT_MAX];
        let mut n = 0;
        let mut put = |b: u8| {
            if let Some(at) = out.get_mut(n) {
                *at = b;
                n += 1;
            }
        };
        HEAD.iter().copied().for_each(&mut put);
        for it in self.items() {
            it.kind.name().bytes().for_each(&mut put);
            for v in [it.x, it.y, it.w, it.h] {
                put(b' ');
                if v > 9 {
                    put(b'0' + v / 10);
                }
                put(b'0' + v % 10);
            }
            put(b'\n');
        }
        (out, n)
    }

    fn push(&mut self, it: Item) -> bool {
        let Some(at) = self.item.get_mut(self.count as usize) else { return false };
        *at = it;
        self.count += 1;
        true
    }

    fn taken(&self) -> u64 {
        self.items().iter().fold(0, |all, it| all | it.cells())
    }

    /// Puts `it` in place of widget i and finds a new place for whatever it covers.
    fn put(&mut self, i: usize, it: Item) -> bool {
        if !it.inside() {
            return false;
        }
        let mut next = *self;
        let mut taken = it.cells();
        let mut lifted = 0u64;
        for (k, at) in next.item.iter_mut().take(self.count as usize).enumerate() {
            if k == i {
                *at = it;
            } else if at.cells() & it.cells() != 0 {
                lifted |= 1 << k;
            } else {
                taken |= at.cells();
            }
        }
        // The large ones first: they have the fewest places to go.
        while lifted != 0 {
            let of = next.item.iter_mut().enumerate().filter(|(k, _)| lifted >> k & 1 != 0);
            let Some((k, large)) = of.reduce(|a, b| if b.1.w * b.1.h > a.1.w * a.1.h { b } else { a }) else { break };
            let Some(place) = settle(*large, taken) else { return false };
            *large = place;
            taken |= place.cells();
            lifted &= !(1 << k);
        }
        *self = next;
        true
    }
}

/// The free place nearest to where it is; when there is none so large, the largest there is.
fn settle(from: Item, taken: u64) -> Option<Item> {
    let mut best: Option<Item> = None;
    let (w0, h0) = from.kind.least();
    for w in (w0..=from.w).rev() {
        for h in (h0..=from.h).rev() {
            if best.is_some_and(|b| b.w * b.h >= w * h) {
                break; // lower ones are smaller still
            }
            if let Some(at) = nearest(Item { w, h, ..from }, taken) {
                best = Some(at);
            }
        }
    }
    best
}
/// One cell more on one side, when all of that side is free.
fn wider(it: &Item, taken: u64) -> Option<Item> {
    let (x, y) = (it.x.checked_sub(1), it.y.checked_sub(1));
    let tries = [
        Some(Item { w: it.w + 1, ..*it }), x.map(|x| Item { x, w: it.w + 1, ..*it }),
        Some(Item { h: it.h + 1, ..*it }), y.map(|y| Item { y, h: it.h + 1, ..*it }),
    ];
    tries.into_iter().flatten().find(|at| at.inside() && at.cells() & taken == 0)
}
fn nearest(from: Item, taken: u64) -> Option<Item> {
    let places = (0..=ROWS - from.h).flat_map(|y| (0..=COLS - from.w).map(move |x| Item { x, y, ..from }));
    places.filter(|at| at.cells() & taken == 0).min_by_key(|at| at.x.abs_diff(from.x) + at.y.abs_diff(from.y))
}

/// One line of the file.
fn parse(line: &[u8]) -> Option<Item> {
    let mut words = line.split(u8::is_ascii_whitespace).filter(|w| !w.is_empty());
    let name = words.next()?;
    let kind = KINDS.into_iter().find(|k| k.name().as_bytes() == name)?;
    let mut number = || {
        let word = words.next().filter(|w| w.len() <= 2)?;
        word.iter().try_fold(0u8, |n, b| b.is_ascii_digit().then(|| n * 10 + b - b'0'))
    };
    Some(item(kind, number()?, number()?, number()?, number()?))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn check_sound(d: &Dash) {
        let mut seen = 0;
        for it in d.items() {
            assert!(it.inside(), "{it:?} leaves the grid");
            assert_eq!(seen & it.cells(), 0, "{it:?} overlaps");
            seen |= it.cells();
        }
    }

    const ALL_CELLS: u64 = (1 << MAX) - 1;

    #[test]
    fn it_starts_full() {
        let d = Dash::first();
        check_sound(&d);
        assert_eq!((d.items().len(), d.taken()), (START.len(), ALL_CELLS));
    }

    #[test]
    fn a_widget_is_drawn_to_any_size() {
        for kind in KINDS {
            let (w0, h0) = kind.least();
            for (w, h) in (w0..=COLS).flat_map(|w| (h0..=ROWS).map(move |h| (w, h))) {
                let mut d = Dash::EMPTY;
                assert!(d.add(kind) && d.shift(0, 0, 0) && d.resize(0, w as i32, h as i32));
                assert_eq!((d.items()[0].w, d.items()[0].h), (w, h));
            }
            let mut d = Dash::EMPTY;
            assert!(d.add(kind) && d.resize(0, -3, 99));
            assert_eq!((d.items()[0].w, d.items()[0].h), (w0, ROWS));
        }
    }

    #[test]
    fn neighbours_make_way_and_shrink_when_they_must() {
        let mut d = Dash::first();
        assert!(d.shift(1, 0, 0));
        check_sound(&d);
        assert_eq!((d.items()[1].x, d.items()[1].y), (0, 0));
        assert_eq!(d.items().len(), START.len());
        // No room at all is no.
        let was = d;
        assert!(!d.resize(1, 8, 5) && d == was);
    }

    #[test]
    fn a_full_board_makes_room_for_one_more() {
        let mut d = Dash::first();
        assert!(!d.add(Clock), "it is there already");
        assert!(d.add(Dice) && d.add(Timer));
        check_sound(&d);
        assert_eq!(d.items().len(), START.len() + 2);
    }

    #[test]
    fn holes_are_grown_into() {
        let mut d = Dash::first();
        d.remove(0);
        d.fill(None);
        check_sound(&d);
        assert_eq!(d.taken(), ALL_CELLS);
        // The one in the hand keeps its size.
        let mut d = Dash::EMPTY;
        assert!(d.add(Clock));
        let was = d;
        d.fill(Some(0));
        assert_eq!(d, was);
    }

    #[test]
    fn file_gives_back_what_was_written() {
        let d = Dash::first();
        let (text, n) = d.write();
        assert_eq!(Dash::read(&text[..n]).unwrap().items(), d.items());
        assert!(Dash::read(b"dash 2\nclock 0 0 4 2\n").is_none(), "that was another grid");
    }

    #[test]
    fn longest_file_fits_its_buffer() {
        let longest = KINDS.iter().map(|k| k.name().len()).max().unwrap() + 4 * 3 + 1;
        assert!(HEAD.len() + longest * MAX <= TEXT_MAX);
    }

    #[test]
    fn damaged_file_keeps_what_makes_sense_once() {
        let d = Dash::read(b"dash 4\nclock 0 0 4 2\nclock 4 0 4 2\nnone 0 0 2 2\nnote 0 0 2 2\ntodo 12 0 2 2\nchat -1 0 2 2\nstore 6 3 99 99\nhub 1 1 255 2\nmoon 4 4 0 1\nrubbish\n\xff\xfe\nsaves 6 3 2 2").unwrap();
        assert_eq!(d.items(), [item(Clock, 0, 0, 4, 2), item(Saves, 6, 3, 2, 2)]);
    }

    #[test]
    fn emptied_board_stays_empty() {
        let (text, n) = Dash::EMPTY.write();
        assert!(Dash::read(&text[..n]).unwrap().items().is_empty());
    }

    #[test]
    fn whatever_is_done_nothing_overlaps_or_gets_lost() {
        let mut seed = 1u32;
        let mut rand = |n: u32| {
            seed ^= seed << 13;
            seed ^= seed >> 17;
            seed ^= seed << 5;
            seed % n
        };
        let mut d = Dash::first();
        for _ in 0..20_000 {
            let was = d;
            let count = was.items().len();
            let at = rand(count.max(1) as u32) as usize;
            let (did, expected) = match rand(9) {
                0 => {
                    d.remove(at);
                    (true, count.saturating_sub(1))
                }
                1 | 2 => {
                    let did = d.add(KINDS[rand(KINDS.len() as u32) as usize]);
                    (did, count + did as usize)
                }
                3 | 4 => (d.resize(at, rand(10) as i32, rand(7) as i32), count),
                5 => {
                    d.fill(None);
                    assert!(count == 0 || d.taken() == ALL_CELLS || !d.items().iter().any(|it| wider(it, d.taken() & !it.cells()).is_some()));
                    (true, count)
                }
                _ => (d.shift(at, rand(12) as i32 - 2, rand(8) as i32 - 1), count),
            };
            assert_eq!(d.items().len(), expected);
            assert!(did || d == was);
            check_sound(&d);
        }
    }
}
