//! What stands where on the board: widgets on a grid of cells, put there and drawn to any size by the
//! person, and the one that has the stage beside it. The board is higher than the glass and is pushed up and
//! down. Only the arithmetic and the text of the file. The grid is one number with a bit for every
//! cell, so asking whether a place is free is a single comparison.

pub const COLS: u8 = 5;
pub const ROWS: u8 = 20;
/// As many as `put` has bits for; the smallest take two cells each.
pub const MAX: usize = 64;
/// The longest the file can be.
pub const TEXT_MAX: usize = HEAD.len() + (MAX + 1) * 24;
/// The file always has this line, so that an emptied page is not taken for a new device.
const HEAD: &[u8] = b"dash 6\n";
/// The board before had four columns of the same size.
const HEAD_OF_FOUR: &[u8] = b"dash 5\n";
const FOUR: u8 = 4;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
#[repr(u8)]
pub enum Kind {
    Resume, Games, Clock, Weather, Storage, Hub, Download, Chat, Store, Saves, Apps,
    Note, Todo, Timer, Days, Music, News, Fresh, Best, World, Today, Gauges,
    Dial, Moon, Graph, Year, Quick, Library, Wall, Alarm, Paint, Calc,
    Pomo, Watch, Record, Term, Flip, Ring, Binary, Date, Week, Hours, Weekend,
    Feels, Humid, Wind, Rain, Wear, Cover, Press, Poster, Recent, Battery, Signal,
    Sound, Bright, Theme, Fortune, Coin, Counter, Breath, Life, Stars, Eyes, Fish,
    Bars, Moni, Status, Scene, Planets, Photo, Desk,
    Own1, Own2, Own3, Own4, Own5, Own6, Own7, Own8, Own9, Own10, Own11, Own12,
    Foil1, Foil2, Foil3, Foil4, Foil5, Foil6, Foil7, Foil8,
    Orbs, Core, Cells, Sonar, Glow, Stone, Capsule, Plane, Compass, Scope, Map, Tape, Vinyl, Medal, Window,
    House, Lamp, Scenes, Radio,
}
use Kind::*;

pub const KINDS: [Kind; 111] = [
    Resume, Games, Clock, Weather, Storage, Hub, Download, Chat, Store, Saves, Apps,
    Note, Todo, Timer, Days, Music, News, Fresh, Best, World, Today, Gauges,
    Dial, Moon, Graph, Year, Quick, Library, Wall, Alarm, Paint, Calc,
    Pomo, Watch, Record, Term, Flip, Ring, Binary, Date, Week, Hours, Weekend,
    Feels, Humid, Wind, Rain, Wear, Cover, Press, Poster, Recent, Battery, Signal,
    Sound, Bright, Theme, Fortune, Coin, Counter, Breath, Life, Stars, Eyes, Fish,
    Bars, Moni, Status, Scene, Planets, Photo, Desk,
    Own1, Own2, Own3, Own4, Own5, Own6, Own7, Own8, Own9, Own10, Own11, Own12,
    Foil1, Foil2, Foil3, Foil4, Foil5, Foil6, Foil7, Foil8,
    Orbs, Core, Cells, Sonar, Glow, Stone, Capsule, Plane, Compass, Scope, Map, Tape, Vinyl, Medal, Window,
    House, Lamp, Scenes, Radio,
];

/// What is offered, shelf by shelf (tray.rs names them). What only opens an app is on none; one that lies on a
/// home already stays there.
pub const SHELVES: [&[Kind]; 6] = [
    &[House, Lamp, Scenes, Moni, Scene, Photo, Desk, Planets, Todo, Note, Record, Music, Radio, Weather, News, Status, Quick],
    &[Clock, Flip, Dial, Ring, Date, Week, Orbs, Core, Cells, Sonar, Glow, Stone, Capsule, Plane, Compass, Scope, Map, Tape, Vinyl, Medal, Window,
      Days, World, Timer, Year, Hours, Weekend, Binary],
    &[Graph, Rain, Feels, Humid, Wind, Wear, Moon, Fortune, Own1, Own2, Own3, Own4, Own5, Own6, Own7, Own8, Own9, Own10, Own11, Own12],
    &[Resume, Games, Fresh, Recent, Poster, Wall, Library, Today, Best, Cover, Bars],
    &[Sound, Bright, Gauges, Battery, Storage, Download],
    &[Fish, Stars, Breath, Life, Coin, Counter],
];
/// The clocks out of core/ui_face_art.h, in its order.
pub const ARTS: [Kind; 15] = [Orbs, Core, Cells, Sonar, Glow, Stone, Capsule, Plane, Compass, Scope, Map, Tape, Vinyl, Medal, Window];
/// The places for widgets that come as files (core/widget.h).
pub const FOILS: [Kind; 8] = [Foil1, Foil2, Foil3, Foil4, Foil5, Foil6, Foil7, Foil8];

impl Kind {
    /// Which of the files it stands for.
    pub fn foil(self) -> Option<i32> {
        (0..).zip(FOILS).find(|&(_, k)| k == self).map(|(n, _)| n)
    }

    /// Which of the drawn clocks it is.
    pub fn art(self) -> Option<i32> {
        (0..).zip(ARTS).find(|&(_, k)| k == self).map(|(n, _)| n)
    }

    /// Which of the owner's own values it shows (core/own.h).
    pub fn own(self) -> Option<i32> {
        (0..).zip([Own1, Own2, Own3, Own4, Own5, Own6, Own7, Own8, Own9, Own10, Own11, Own12]).find(|&(_, k)| k == self).map(|(n, _)| n)
    }

    /// The smallest it still says something at.
    pub const fn least(self) -> (u8, u8) {
        match self {
            House | Moni | Resume | Fresh | Best | Days | Library | Wall | World | Recent | Press | Year => (2, 3),
            Todo | Desk => (3, 2),
            Status => (4, 1),
            Foil1 | Foil2 | Foil3 | Foil4 | Foil5 | Foil6 | Foil7 | Foil8
            | Own1 | Own2 | Own3 | Own4 | Own5 | Own6 | Own7 | Own8 | Own9 | Own10 | Own11 | Own12 | Scene | Planets | Photo
            | Orbs | Core | Cells | Sonar | Glow | Stone | Capsule | Plane | Compass | Scope | Map | Tape | Vinyl | Medal | Window | Lamp | Scenes
            | Clock | Music | Radio | News | Weather | Storage | Hub | Download | Graph | Gauges | Week | Hours | Fortune | Quick | Bars => (2, 2),
            _ => (1, 2),
        }
    }

    /// How large it is when there is room.
    pub const fn start(self) -> (u8, u8) {
        match self {
            House | Scene | Planets | Photo | Desk | Moni | Games | Best | Graph | Year | Gauges | Quick | Fish | Press => (4, 3),
            Scenes | Clock | Todo | Fortune | Week | Hours | News => (4, 2),
            Status => (4, 1),
            Foil1 | Foil2 | Foil3 | Foil4 | Foil5 | Foil6 | Foil7 | Foil8
            | Resume | Fresh | Music | Radio | Weather | Note | Days | Today | Dial | Moon | Library | Wall | World | Ring | Date
            | Record | Humid | Wind | Cover | Poster | Recent | Life | Eyes | Breath | Flip | Timer
            | Orbs | Core | Cells | Sonar | Glow | Stone | Capsule | Plane | Compass | Scope | Map | Tape | Vinyl | Medal | Window => (2, 3),
            Sound | Bright => (1, 3),
            Lamp | Own1 | Own2 | Own3 | Own4 | Own5 | Own6 | Own7 | Own8 | Own9 | Own10 | Own11 | Own12 | Bars | Storage | Hub | Download | Feels | Rain | Wear | Weekend | Battery | Binary => (2, 2),
            _ => (1, 2),
        }
    }

    /// Has it more to show when it is given the stage?
    pub const fn is_large(self) -> bool {
        self.start().0 >= 2 && !matches!(self, Status | Storage | Hub | Download)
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
            Paint => "paint",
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
            Moni => "moni",
            Status => "status",
            Scene => "scene",
            Planets => "planets",
            Photo => "photo",
            Desk => "desk",
            Own1 => "own1",
            Own2 => "own2",
            Own3 => "own3",
            Own4 => "own4",
            Own5 => "own5",
            Own6 => "own6",
            Own7 => "own7",
            Own8 => "own8",
            Own9 => "own9",
            Own10 => "own10",
            Own11 => "own11",
            Own12 => "own12",
            Foil1 => "foil1",
            Foil2 => "foil2",
            Foil3 => "foil3",
            Foil4 => "foil4",
            Foil5 => "foil5",
            Foil6 => "foil6",
            Foil7 => "foil7",
            Foil8 => "foil8",
            Orbs => "orbs",
            Core => "core",
            Cells => "cells",
            Sonar => "sonar",
            Glow => "glow",
            Stone => "stone",
            Capsule => "capsule",
            Plane => "plane",
            Compass => "compass",
            Scope => "scope",
            Map => "map",
            Tape => "tape",
            Vinyl => "vinyl",
            Medal => "medal",
            Window => "window",
            House => "house",
            Lamp => "lamp",
            Scenes => "scenes",
            Radio => "radio",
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
    fn cells(&self) -> u128 {
        let row = ((1u128 << self.w) - 1) << self.x;
        (self.y..self.y + self.h).fold(0, |all, y| all | row << (y * COLS))
    }
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub struct Dash {
    /// The one on the stage. It is not among the items.
    pub stage: Kind,
    count: u8,
    item: [Item; MAX],
}

const NOTHING: Item = item(Resume, 0, 0, 0, 0);

/// What stands there before anybody arranged it.
static START: [Item; 15] = [
    // Two glasses full, each eight lines high: what is used all day comes first.
    item(Flip, 0, 0, 3, 3), item(Weather, 3, 0, 2, 3),
    item(Music, 0, 3, 2, 3), item(Timer, 2, 3, 1, 3), item(Sound, 3, 3, 1, 3), item(Bright, 4, 3, 1, 3),
    item(Radio, 0, 6, 3, 2), item(Record, 3, 6, 1, 2), item(Moon, 4, 6, 1, 2),
    item(Fresh, 0, 8, 3, 3), item(Date, 3, 8, 2, 3),
    item(Week, 0, 11, 5, 2),
    item(Todo, 0, 13, 3, 2), item(Feels, 3, 13, 2, 2),
    item(Status, 0, 15, 5, 1),
];

impl Dash {
    pub const EMPTY: Dash = Dash { stage: Moni, count: 0, item: [NOTHING; MAX] };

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
        self.stage == kind || self.items().iter().any(|it| it.kind == kind)
    }

    /// How many rows are used.
    pub fn tall(&self) -> u8 {
        self.items().iter().map(|it| it.y + it.h).max().unwrap_or(0)
    }

    /// Widget i and the one on the stage change places. False when the other finds no room on the board.
    pub fn to_stage(&mut self, i: usize) -> bool {
        let Some(&it) = self.items().get(i) else { return false };
        let mut next = *self;
        let (off, (w, h)) = (self.stage, self.stage.start());
        next.stage = it.kind;
        next.item[i] = Item { kind: off, ..it };
        // As it likes to be, or as the one was whose place it takes. The others keep their size: what is below goes down.
        let (w0, h0) = off.least();
        let (w1, h1) = (it.w.max(w0), if it.h >= h0 && it.w < w { it.h } else { h });
        let mut pushed = next;
        let more = h1.saturating_sub(it.h);
        for (k, at) in pushed.item.iter_mut().take(self.count as usize).enumerate() {
            if k != i && at.y >= it.y + it.h {
                at.y += more;
            }
        }
        let new = Item { kind: off, w: w1, h: h1, ..it };
        if pushed.tall() <= ROWS && new.inside() && pushed.items().iter().enumerate().all(|(k, at)| k == i || at.cells() & new.cells() == 0) {
            pushed.item[i] = new;
            pushed.rise();
            *self = pushed;
            return true;
        }
        let ok = next.put(i, Item { kind: off, x: it.x.min(COLS - w), y: it.y, w, h })
            || next.put(i, Item { kind: off, x: it.x.min(COLS - w0), y: it.y, w: w0, h: h0 });
        if !ok {
            // The free cells are scattered: close up first, then any place will do.
            next.remove(i);
            next.rise();
            if !next.add(off) {
                return false;
            }
        }
        next.rise();
        *self = next;
        true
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

    /// To any size. What it comes to lie on goes down, and every line under that with it, as long as there is room.
    pub fn resize(&mut self, i: usize, w: i32, h: i32) -> bool {
        self.stretched(i, w, h).is_some_and(|it| self.press_down(i, it) || self.put(i, it))
    }

    /// A new one with its corner in that cell. What is there goes down line by line, else each finds another place.
    pub fn insert(&mut self, kind: Kind, x: i32, y: i32) -> bool {
        let i = self.items().len();
        if self.has(kind) || i == MAX {
            return false;
        }
        for (w, h) in [kind.start(), kind.least()] {
            let mut next = *self;
            let it = item(kind, x.clamp(0, (COLS - w) as i32) as u8, y.clamp(0, (ROWS - h) as i32) as u8, w, h);
            if next.push(it) && (next.press_down(i, it) || next.put(i, it)) {
                *self = next;
                return true;
            }
        }
        false
    }

    /// Puts `it` in place of widget i. The line it covers and all under it go down together, so that they stay as they
    /// are to each other. False when they would leave the board, and then nothing has changed.
    fn press_down(&mut self, i: usize, it: Item) -> bool {
        if !it.inside() {
            return false;
        }
        let covered = |(k, at): &(usize, &Item)| *k != i && at.cells() & it.cells() != 0;
        let mut next = *self;
        next.item[i] = it;
        if let Some(top) = self.items().iter().enumerate().filter(covered).map(|(_, at)| at.y).min() {
            let by = it.y + it.h - top;
            for (_, at) in next.item.iter_mut().take(self.count as usize).enumerate().filter(|(k, at)| *k != i && at.y >= top) {
                at.y += by;
                if at.y + at.h > ROWS {
                    return false;
                }
            }
        }
        *self = next;
        true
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

    /// Everything goes up as far as there is nothing above it.
    pub fn rise(&mut self) {
        let count = self.count as usize;
        let mut taken = 0u128;
        for row in 0..ROWS {
            // Those below are not in the way: each only leaves rows to them.
            for it in self.item.iter_mut().take(count).filter(|it| it.y == row) {
                while let Some(up) = it.y.checked_sub(1).map(|y| Item { y, ..*it }).filter(|up| up.cells() & taken == 0) {
                    *it = up;
                }
                taken |= it.cells();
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
        let is_of_four = text.starts_with(HEAD_OF_FOUR);
        if !is_of_four && !text.starts_with(HEAD) {
            return None;
        }
        let mut d = Dash::EMPTY;
        let on = |line: &[u8]| line.strip_prefix(b"stage ").and_then(|name| KINDS.into_iter().find(|k| k.name().as_bytes() == name));
        if let Some(kind) = text.split(|&b| b == b'\n').find_map(on) {
            d.stage = kind;
        }
        for line in text.split(|&b| b == b'\n') {
            let Some(mut it) = parse(line) else { continue };
            // What ended at the right edge still does.
            if is_of_four && it.w <= FOUR && it.x == FOUR - it.w {
                it.w += COLS - FOUR;
            }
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
        b"stage ".iter().copied().chain(self.stage.name().bytes()).chain([b'\n']).for_each(&mut put);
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

    fn taken(&self) -> u128 {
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
fn settle(from: Item, taken: u128) -> Option<Item> {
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
fn nearest(from: Item, taken: u128) -> Option<Item> {
    let places = (0..=ROWS - from.h).flat_map(|y| (0..=COLS - from.w).map(move |x| Item { x, y, ..from }));
    places.filter(|at| at.cells() & taken == 0).min_by_key(|at| at.x.abs_diff(from.x) + at.y.abs_diff(from.y))
}

/// One line of the file.
fn parse(line: &[u8]) -> Option<Item> {
    let mut words = line.split(u8::is_ascii_whitespace).filter(|w| !w.is_empty());
    let name = words.next()?;
    // There was one with dice. Where it lay, one speaks a note now.
    let name = if name == b"dice" { b"record" } else { name };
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

    #[test]
    fn what_is_offered_is_there_once() {
        let all: Vec<Kind> = SHELVES.iter().flat_map(|s| s.iter().copied()).collect();
        for (i, k) in all.iter().enumerate() {
            assert!(KINDS.contains(k) && !all[..i].contains(k), "{k:?}");
        }
        assert!(Dash::first().items().iter().all(|it| all.contains(&it.kind)), "the first home has nothing one cannot put back");
    }

    fn check_sound(d: &Dash) {
        let mut seen = 0;
        for it in d.items() {
            assert!(it.inside(), "{it:?} leaves the grid");
            assert_eq!(seen & it.cells(), 0, "{it:?} overlaps");
            seen |= it.cells();
        }
    }

    /// Nothing hangs in the air.
    fn check_risen(d: &Dash) {
        for it in d.items().iter().filter(|it| it.y > 0) {
            let under = Item { y: it.y - 1, ..*it }.cells() & !it.cells();
            assert_ne!(under & (d.taken() & !it.cells()), 0, "{it:?} could go up");
        }
    }

    #[test]
    fn it_starts_with_every_widget_in_its_place() {
        let d = Dash::first();
        check_sound(&d);
        check_risen(&d);
        assert_eq!((d.items().len(), d.stage, d.tall()), (START.len(), Moni, 16));
        for it in d.items() {
            let (w, h) = it.kind.least();
            assert!(it.w >= w && it.h >= h, "{it:?} is too small");
        }
    }

    #[test]
    fn a_widget_is_drawn_to_any_size() {
        for kind in KINDS {
            let (w0, h0) = kind.least();
            for (w, h) in (w0..=COLS).flat_map(|w| (h0..=ROWS).map(move |h| (w, h))) {
                let mut d = Dash { stage: if kind == Moni { Clock } else { Moni }, ..Dash::EMPTY };
                assert!(d.add(kind) && d.shift(0, 0, 0) && d.resize(0, w as i32, h as i32));
                assert_eq!((d.items()[0].w, d.items()[0].h), (w, h));
            }
            let mut d = Dash { stage: if kind == Moni { Clock } else { Moni }, ..Dash::EMPTY };
            assert!(d.add(kind) && d.resize(0, -3, 99));
            assert_eq!((d.items()[0].w, d.items()[0].h), (w0, ROWS));
        }
    }

    #[test]
    fn files_have_places_of_their_own() {
        for (n, kind) in FOILS.into_iter().enumerate() {
            assert_eq!((kind.foil(), KINDS[kind as usize]), (Some(n as i32), kind));
        }
        assert_eq!(Clock.foil(), None);
    }

    #[test]
    fn neighbours_make_way() {
        let mut d = Dash::first();
        assert!(d.shift(4, 0, 0));
        check_sound(&d);
        assert_eq!((d.items()[4].x, d.items()[4].y), (0, 0));
        assert_eq!(d.items().len(), START.len());
        // No room at all is no.
        let was = d;
        assert!(!d.resize(1, COLS as i32, ROWS as i32) && d == was);
    }

    #[test]
    fn a_line_goes_down_as_one() {
        let mut d = Dash::EMPTY;
        for (kind, x, y, w, h) in [(Kind::Music, 0, 0, 2, 2), (Kind::Sound, 2, 0, 1, 2), (Kind::Todo, 0, 2, 3, 2), (Kind::Bright, 3, 2, 1, 2), (Kind::News, 0, 4, 4, 2)] {
            assert!(d.push(item(kind, x, y, w, h)));
        }
        assert!(d.resize(0, 2, 4));
        let at = |k: Kind| d.items().iter().find(|it| it.kind == k).map(|it| (it.x, it.y, it.w, it.h));
        assert_eq!(at(Kind::Music), Some((0, 0, 2, 4)));
        assert_eq!(at(Kind::Sound), Some((2, 0, 1, 2)));
        assert_eq!((at(Kind::Todo), at(Kind::Bright)), (Some((0, 4, 3, 2)), Some((3, 4, 1, 2))));
        assert_eq!(at(Kind::News), Some((0, 6, 4, 2)));
        let was = d;
        assert!(d.insert(Kind::Clock, 0, 4) && d.items().len() == 6);
        assert_eq!(d.items()[5].y, 4);
        assert!(!d.insert(Kind::Clock, 0, 0) && was.items().len() == 5);
    }
    #[test]
    fn one_more_finds_room() {
        let mut d = Dash::first();
        assert!(!d.add(Flip) && !d.add(Moni), "they are there already");
        assert!(d.add(Coin) && d.add(Counter) && d.add(Planets));
        check_sound(&d);
        assert_eq!(d.items().len(), START.len() + 3);
    }

    #[test]
    fn holes_close_from_below() {
        let mut d = Dash::first();
        d.remove(11); // the line across all of it
        d.rise();
        check_sound(&d);
        check_risen(&d);
        assert_eq!(d.tall(), 14);
    }

    #[test]
    fn whoever_has_the_stage_gives_it_up() {
        for i in 0..START.len() {
            let mut d = Dash::first();
            let kind = d.items()[i].kind;
            assert!(d.to_stage(i), "{kind:?}");
            check_sound(&d);
            check_risen(&d);
            assert_eq!((d.stage, d.items().len()), (kind, START.len()));
            assert!(d.items().iter().any(|it| it.kind == Moni) && d.has(kind));
        }
        assert!(!Dash::first().to_stage(99));
    }

    #[test]
    fn file_gives_back_what_was_written() {
        let d = Dash::first();
        let (text, n) = d.write();
        assert_eq!(Dash::read(&text[..n]).unwrap().items(), d.items());
        let mut d = d;
        assert!(d.to_stage(1));
        let (text, n) = d.write();
        assert_eq!(Dash::read(&text[..n]).unwrap().stage, Weather);
        assert!(Dash::read(b"dash 4\nclock 0 0 4 2\n").is_none(), "that was another grid");
    }

    #[test]
    fn a_board_of_four_columns_fills_the_fifth() {
        let d = Dash::read(b"dash 5\nstage clock\nmoni 0 0 4 3\nmusic 0 3 2 3\nbright 2 3 1 3\nsound 3 3 1 3\nsaves 3 14 1 2").unwrap();
        assert_eq!((d.stage, d.items()), (Clock, &[item(Moni, 0, 0, 5, 3), item(Music, 0, 3, 2, 3), item(Bright, 2, 3, 1, 3), item(Sound, 3, 3, 2, 3), item(Saves, 3, 14, 2, 2)][..]));
        let (text, n) = d.write();
        assert_eq!(Dash::read(&text[..n]).unwrap().items(), d.items(), "and only once");
    }

    #[test]
    fn longest_file_fits_its_buffer() {
        let longest = KINDS.iter().map(|k| k.name().len()).max().unwrap() + 4 * 3 + 1;
        assert!(HEAD.len() + longest * (MAX + 1) <= TEXT_MAX);
    }

    #[test]
    fn damaged_file_keeps_what_makes_sense_once() {
        let d = Dash::read(b"dash 6\nstage nobody\nclock 0 0 4 2\nclock 0 4 4 2\nnone 0 0 2 2\nnote 0 0 2 2\ntodo 12 0 2 2\nchat -1 0 2 2\nstore 2 3 99 99\nhub 1 1 255 2\nmoon 2 4 0 1\nmoni 0 5 2 2\nrubbish\n\xff\xfe\nsaves 2 14 2 2").unwrap();
        assert_eq!(d.items(), [item(Clock, 0, 0, 4, 2), item(Saves, 2, 14, 2, 2)]);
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
                3 | 4 => (d.resize(at, rand(7) as i32, rand(9) as i32), count),
                5 => {
                    d.rise();
                    check_risen(&d);
                    (true, count)
                }
                6 => (d.to_stage(at), count),
                _ => (d.shift(at, rand(8) as i32 - 2, rand(23) as i32 - 1), count),
            };
            assert_eq!(d.items().len(), expected);
            assert!(did || d == was);
            check_sound(&d);
        }
    }
}
