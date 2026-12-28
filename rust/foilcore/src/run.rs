//! Runs a core on a PC the way the system does, and holds it to the rules of docs/PLUGINS.md.
//!
//! An example of three lines in the core's crate makes a program of it: rust/cores/demo/examples/run.rs.
use crate::abi::{Core, Run};
use std::ffi::{c_char, c_void, CStr, CString};
use std::time::Instant;

const GUARD: usize = 4096;
const MARK: u8 = 0xa5;
const AGAIN: usize = 600;

/// Memory with a marked strip on both sides, to see who steps over the edge.
struct Room {
    all: Vec<u128>,
    bytes: usize,
}
impl Room {
    fn new(bytes: usize) -> Room {
        let mut r = Room { all: vec![0; (bytes + 2 * GUARD).div_ceil(16)], bytes };
        let b = r.raw();
        b[..GUARD].fill(MARK);
        b[GUARD + bytes..].fill(MARK);
        r
    }
    fn raw(&mut self) -> &mut [u8] {
        unsafe { std::slice::from_raw_parts_mut(self.all.as_mut_ptr().cast(), self.all.len() * 16) }
    }
    fn at(&mut self) -> *mut u8 {
        self.raw()[GUARD..].as_mut_ptr()
    }
    fn is_whole(&mut self) -> bool {
        let n = self.bytes;
        let b = self.raw();
        b[..GUARD].iter().chain(&b[GUARD + n..]).all(|&v| v == MARK)
    }
}

struct Behind {
    game: Vec<u8>,
    words: Option<String>,
}
unsafe extern "C" fn read(run: *const Run, at: u32, out: *mut u8, bytes: u32) -> u32 {
    let game = &(*(*run).system.cast::<Behind>()).game;
    let from = (at as usize).min(game.len());
    let n = (bytes as usize).min(game.len() - from);
    std::ptr::copy_nonoverlapping(game[from..].as_ptr(), out, n);
    n as u32
}
unsafe extern "C" fn fail(run: *const Run, words: *const c_char) {
    (*(*run).system.cast::<Behind>()).words = Some(CStr::from_ptr(words).to_string_lossy().into_owned());
}

fn hash(h: u64, bytes: &[u8]) -> u64 {
    bytes.iter().fold(h, |h, &b| (h ^ b as u64).wrapping_mul(0x100000001b3))
}
fn as_bytes<T>(v: &[T]) -> &[u8] {
    unsafe { std::slice::from_raw_parts(v.as_ptr().cast(), std::mem::size_of_val(v)) }
}

/// One game that runs.
pub struct Playing<'c> {
    core: &'c Core,
    run: Box<Run>,
    behind: Box<Behind>,
    _extension: CString,
    quick: Room,
    big: Room,
    pub picture: Vec<u16>,
    pub sound: Vec<i16>,
}
impl<'c> Playing<'c> {
    /// Err: what it told the person.
    pub fn new(core: &'c Core, game: &[u8], extension: &str) -> Result<Playing<'c>, String> {
        let mut behind = Box::new(Behind { game: game.to_vec(), words: None });
        let (mut quick, mut big) = (Room::new(core.quick as usize), Room::new(core.big as usize));
        let extension = CString::new(extension).unwrap();
        let mut run = Box::new(Run {
            size: size_of::<Run>() as u32,
            rom_size: game.len() as u32,
            rom: if core.flags & 1 != 0 { behind.game.as_ptr() } else { std::ptr::null() },
            extension: extension.as_ptr(),
            quick: quick.at().cast(),
            big: big.at().cast(),
            system: std::ptr::from_mut(&mut *behind).cast(),
            read,
            fail,
        });
        let good = unsafe { (core.start)(&mut *run) };
        let mut p = Playing { core, run, behind, _extension: extension, quick, big, picture: vec![0; core.width as usize * core.height as usize], sound: vec![] };
        p.guard()?;
        if good { Ok(p) } else { Err(p.words()) }
    }
    fn words(&mut self) -> String {
        self.behind.words.take().unwrap_or("BROKEN: it failed and did not say why".into())
    }
    fn guard(&mut self) -> Result<(), String> {
        if self.quick.is_whole() && self.big.is_whole() { Ok(()) } else { Err("BROKEN: it wrote outside its memory".into()) }
    }
    /// Pairs of sound of this frame.
    pub fn frame(&mut self, keys: u32, seen: bool) -> Result<usize, String> {
        let mut out = vec![0i16; crate::SOUND_MOST * 2];
        let mut new = false;
        let n = unsafe { (self.core.frame)(&mut *self.run, keys, if seen { self.picture.as_mut_ptr() } else { std::ptr::null_mut() }, out.as_mut_ptr(), &mut new) };
        if n < 0 {
            return Err(self.words());
        }
        self.sound.extend_from_slice(&out[..n as usize * 2]);
        Ok(n as usize)
    }
    pub fn save(&mut self) -> Vec<u8> {
        let n = unsafe { (self.core.save)(&mut *self.run, std::ptr::null_mut()) };
        let mut all = vec![0u8; n as usize];
        unsafe { (self.core.save)(&mut *self.run, all.as_mut_ptr().cast::<c_void>()) };
        all
    }
    pub fn load(&mut self, data: &[u8]) -> bool {
        unsafe { (self.core.load)(&mut *self.run, data.as_ptr().cast(), data.len() as u32) }
    }
    pub fn battery(&mut self) -> &mut [u8] {
        let mut n = 0;
        let at = unsafe { (self.core.battery)(&mut *self.run, &mut n) };
        if n == 0 { &mut [] } else { unsafe { std::slice::from_raw_parts_mut(at.cast(), n as usize) } }
    }
    /// What all of the next `frames` looked and sounded like.
    fn trace(&mut self, from: usize, frames: usize, seen: bool) -> Result<u64, String> {
        let mut h = 0xcbf29ce484222325;
        for i in from..from + frames {
            self.sound.clear();
            self.frame(played(i), seen)?;
            h = hash(h, as_bytes(&self.sound));
            if seen {
                h = hash(h, as_bytes(&self.picture));
            }
        }
        self.guard()?;
        Ok(h)
    }
}
impl Drop for Playing<'_> {
    fn drop(&mut self) {
        if let Some(stop) = self.core.stop {
            unsafe { stop(&mut *self.run) }
        }
    }
}

/// Keys that are the same each time: a new pick every eighth of a second.
fn played(frame: usize) -> u32 {
    let mut x = (frame as u32 / 8).wrapping_mul(0x9e3779b9) ^ 0x5bd1e995;
    x ^= x >> 15;
    x & (x >> 12) & 0xfff
}

/// The rules one after another: what each is, and whether it holds.
pub fn check(core: &Core, game: &[u8], extension: &str, frames: usize) -> Vec<(&'static str, Result<(), String>)> {
    let begin = || Playing::new(core, game, extension);
    let same = |a: bool, words: &str| if a { Ok(()) } else { Err(words.to_string()) };
    let mut out = vec![];
    out.push(("the same keys give the same pictures and sounds", (|| {
        let (a, b) = (begin()?.trace(0, frames, true)?, begin()?.trace(0, frames, true)?);
        same(a == b, "two runs differ")
    })()));
    out.push(("a picture nobody sees changes nothing", (|| {
        let (mut a, mut b) = (begin()?, begin()?);
        a.trace(0, frames, true)?;
        b.trace(0, frames, false)?;
        same(a.trace(frames, 60, false)? == b.trace(frames, 60, false)?, "the sound is another when no picture is drawn")
    })()));
    out.push(("it goes on from a spot as if it had never stopped", (|| {
        let mut a = begin()?;
        a.trace(0, frames, true)?;
        let spot = a.save();
        let went = a.trace(frames, AGAIN, true)?;
        // In another run, further on, and in the same one, back.
        let mut b = begin()?;
        b.trace(0, 30, true)?;
        same(b.load(&spot), "it does not take its own spot")?;
        b.picture.fill(0);
        let mut c = begin()?;
        same(c.load(&spot), "it does not take its own spot")?;
        c.picture.fill(0);
        let (there, fresh) = (b.trace(frames, AGAIN, true)?, c.trace(frames, AGAIN, true)?);
        same(there == fresh, "something of the game before is left after load()")?;
        // The first picture may only be drawn in part; from the sound on it has to be the same.
        same(there == went || { a.load(&spot); a.picture.fill(0); a.trace(frames, AGAIN, true)? == there }, "it goes on another way")
    })()));
    out.push(("a spot of another size is not taken", (|| {
        let mut a = begin()?;
        let spot = a.save();
        let short = spot.len().saturating_sub(1);
        same(spot.is_empty() || !a.load(&spot[..short]), "it took half a spot")
    })()));
    out.push(("a spot full of nonsense does no harm", (|| {
        let mut a = begin()?;
        a.trace(0, 30, true)?;
        let mut spot = a.save();
        let mut x = 1u32;
        for b in &mut spot {
            x = x.wrapping_mul(1664525).wrapping_add(1013904223);
            *b = (x >> 24) as u8;
        }
        if a.load(&spot) {
            for i in 0..120 {
                if a.frame(played(i), true).is_err() {
                    break;
                }
            }
        }
        a.guard()
    })()));
    out.push(("broken games do no harm", (|| {
        let mut x = 7u32;
        let cuts = [0, 1, 15, 100, 511, game.len() / 2, game.len().saturating_sub(1)];
        for n in 0..40 {
            let mut bad = game[..if n < cuts.len() { cuts[n].min(game.len()) } else { game.len() }].to_vec();
            if n >= cuts.len() {
                for _ in 0..1 + n * 4 {
                    x = x.wrapping_mul(1664525).wrapping_add(1013904223);
                    // Mostly in the head, where sizes and kinds stand.
                    let most = if n % 2 == 0 { bad.len().min(512) } else { bad.len() };
                    if most > 0 {
                        bad[(x >> 8) as usize % most] = x as u8;
                    }
                }
            }
            match Playing::new(core, &bad, extension) {
                Err(words) if words.starts_with("BROKEN") => return Err(words),
                Err(_) => {}
                Ok(mut p) => {
                    for i in 0..60 {
                        match p.frame(played(i), true) {
                            Err(words) if words.starts_with("BROKEN") => return Err(words),
                            Err(_) => break,
                            Ok(_) => {}
                        }
                    }
                    p.guard()?;
                }
            }
        }
        Ok(())
    })()));
    out
}

fn bmp(picture: &[u16], w: usize, h: usize) -> Vec<u8> {
    let row = (w * 3).div_ceil(4) * 4;
    let mut out = b"BM".to_vec();
    for v in [54 + row * h, 0, 54, 40, w, h] {
        out.extend((v as u32).to_le_bytes());
    }
    out.extend([1, 0, 24, 0]);
    out.resize(54, 0);
    for y in (0..h).rev() {
        for &p in &picture[y * w..(y + 1) * w] {
            let (r, g, b) = (p >> 11 & 31, p >> 5 & 63, p & 31);
            out.extend([(b << 3 | b >> 2) as u8, (g << 2 | g >> 4) as u8, (r << 3 | r >> 2) as u8]);
        }
        out.resize(54 + row * (h - y), 0);
    }
    out
}
fn wav(sound: &[i16]) -> Vec<u8> {
    let n = sound.len() as u32 * 2;
    let mut out = b"RIFF".to_vec();
    out.extend((n + 36).to_le_bytes());
    out.extend(b"WAVEfmt \x10\0\0\0\x01\0\x02\0");
    out.extend(crate::RATE.to_le_bytes());
    out.extend((crate::RATE * 4).to_le_bytes());
    out.extend(b"\x04\0\x10\0data");
    out.extend(n.to_le_bytes());
    out.extend(sound.iter().flat_map(|v| v.to_le_bytes()));
    out
}

/// `run <game> [frames] [--idle]`: the rules, the speed, last.bmp and sound.wav beside where it is started.
pub fn main(core: &Core) {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let (words, flags): (Vec<_>, Vec<_>) = args.into_iter().partition(|a| !a.starts_with("--"));
    let idle = flags.iter().any(|f| f == "--idle"); // no keys pressed, as test cartridges want it
    let Some(path) = words.first() else {
        eprintln!("run <game> [frames] [--idle]");
        std::process::exit(2);
    };
    let frames = words.get(1).and_then(|n| n.parse().ok()).unwrap_or(600usize);
    let game = std::fs::read(path).unwrap_or_else(|e| panic!("{path}: {e}"));
    let extension = path.rsplit('.').next().unwrap_or("").to_lowercase();
    println!("memory   quick {} big {} bytes", core.quick, core.big);
    let mut p = match Playing::new(core, &game, &extension) {
        Ok(p) => p,
        Err(words) => {
            eprintln!("it does not start: {words}");
            std::process::exit(1);
        }
    };
    let began = Instant::now();
    for i in 0..frames {
        if let Err(words) = p.frame(if idle { 0 } else { played(i) }, true) {
            eprintln!("it stopped in frame {i}: {words}");
            std::process::exit(1);
        }
    }
    let us = began.elapsed().as_micros() as f64 / frames.max(1) as f64;
    println!("speed    {us:.1} us a frame here, of {} it has", core.frame_us);
    println!("sound    {} pairs a second", (p.sound.len() / 2) as u64 * 1_000_000 / (frames.max(1) as u64 * core.frame_us as u64));
    println!("spot     {} bytes, battery {}", p.save().len(), p.battery().len());
    std::fs::write("last.bmp", bmp(&p.picture, core.width as usize, core.height as usize)).expect("last.bmp");
    std::fs::write("sound.wav", wav(&p.sound)).expect("sound.wav");
    let mut bad = 0;
    for (rule, held) in check(core, &game, &extension, frames.min(600)) {
        match held {
            Ok(()) => println!("ok       {rule}"),
            Err(words) => {
                println!("WRONG    {rule}: {words}");
                bad += 1;
            }
        }
    }
    std::process::exit((bad > 0) as i32);
}
