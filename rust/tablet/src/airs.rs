//! Widgets about the weather, each about one thing of it. The moving ones are in toys.rs.

use core::ffi::CStr;

use crate::c::*;
use crate::dash::Kind;
use crate::faces::{big, told};
use crate::home::Do;
use crate::lv::*;
use crate::text::Text;

/// What is known of the weather now.
pub fn now() -> Option<foil_weather_t> {
    let mut now = core::mem::MaybeUninit::<foil_weather_t>::zeroed();
    // All of it is numbers, and it started out as zeroes.
    unsafe { foil_weather(now.as_mut_ptr()).then(|| now.assume_init()) }
}
pub fn opens() -> Action {
    Do::Open.action(Kind::Weather as i32)
}
pub fn nothing(b: Obj, w: i32) -> Action {
    let is_wide = w > 230;
    b.picture(Fixed(unsafe { ui_sky(SKY_PARTLY as i32, true) })).align(LV_ALIGN_CENTER, 0, if is_wide { -18 } else { 0 });
    if is_wide {
        b.text(c"아직 날씨 정보가 없습니다", plain(), theme().quiet).align(LV_ALIGN_CENTER, 0, 26);
    }
    opens()
}
pub fn degrees(v: i32) -> Text<16> {
    Text::new().num(v, 1).add("°".as_bytes())
}

pub fn feels(b: Obj, w: i32, h: i32) -> Action {
    let (t, Some(now)) = (theme(), now()) else { return nothing(b, w) };
    if h < 170 {
        told(b, w, h, degrees(now.feels).as_ptr(), c"체감 온도", t.ink, t.quiet);
        return opens();
    }
    b.text(c"체감 온도", plain(), t.quiet).align(LV_ALIGN_TOP_MID, 0, 14);
    big(b, degrees(now.feels).as_ptr(), t.ink, (0, -8), (w - 32, h - 110));
    // Where that is between the least and the most of the day.
    let (low, high) = (now.low.min(now.feels), now.high.max(now.feels));
    let long = w - 48;
    let track = b.plate(24, h - 50, long, 8, t.line, PILL);
    let at = (long - 18) * (now.feels - low) / (high - low).max(1);
    track.plate(at, -5, 18, 18, INK, PILL);
    b.text_at(degrees(low).as_ptr(), bold(18), t.quiet).align(LV_ALIGN_BOTTOM_LEFT, 24, -10);
    b.text_at(degrees(high).as_ptr(), bold(18), t.quiet).align(LV_ALIGN_BOTTOM_RIGHT, -24, -10);
    opens()
}

pub fn rain(b: Obj, w: i32, h: i32) -> Action {
    let (t, Some(now)) = (theme(), now()) else { return nothing(b, w) };
    const DROPS: i32 = 10;
    let words = Text::<8>::new().num(now.rain, 1).add(b"%");
    big(b, words.as_ptr(), t.ink, (0, -20), (w - 32, h - 58));
    let step = (w - 32) / DROPS;
    for i in 0..DROPS {
        let is_lit = i * 100 / DROPS < now.rain;
        b.plate(16 + i * step + 2, h - 50, step - 4, 9, if is_lit { INK } else { t.line }, PILL);
    }
    b.text(c"비 올 확률", plain(), t.quiet).align(LV_ALIGN_BOTTOM_MID, 0, -10);
    opens()
}

/// What to put on, by how warm it feels.
fn advice(feels: i32) -> &'static CStr {
    match feels {
        28.. => c"민소매와 반바지",
        23..=27 => c"반소매와 얇은 셔츠",
        20..=22 => c"얇은 긴소매",
        17..=19 => c"얇은 겉옷",
        12..=16 => c"재킷이나 카디건",
        9..=11 => c"트렌치코트",
        5..=8 => c"두꺼운 코트",
        _ => c"패딩과 목도리",
    }
}
pub fn wear(b: Obj, w: i32, h: i32) -> Action {
    let (t, Some(now)) = (theme(), now()) else { return nothing(b, w) };
    let words = word(advice(now.feels)).as_ptr();
    b.text(c"오늘 옷차림", plain(), t.quiet).align(LV_ALIGN_TOP_MID, 0, 16);
    // Two lines when one would be too small to read.
    let size = crate::faces::fit(words, w - 28, (h - 52) * 2 / 3).min(40);
    if size > 18 || w > 230 {
        b.text_at(words, bold(size), t.ink).align(LV_ALIGN_CENTER, 0, 14);
    } else {
        crate::news::lines(b, words, bold(18), t.ink, (14, 46), w - 28, 2);
    }
    opens()
}
