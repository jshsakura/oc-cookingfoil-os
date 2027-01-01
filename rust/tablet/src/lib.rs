//! The tablet's client, after the one on the Switch: a slim rail down the left, a home the
//! person arranges, and pages laid out in the panel's own pixels.
//!
//! No heap and no standard library. LVGL and the system under it are C (c.rs); this is called from
//! core/ui.c, always on the thread that runs LVGL.
#![cfg_attr(not(test), no_std)]

pub mod dash;
#[cfg(not(test))]
#[allow(non_camel_case_types, non_upper_case_globals, non_snake_case, dead_code)]
mod c;
#[cfg(not(test))]
mod airs;
#[cfg(not(test))]
mod arts;
#[cfg(not(test))]
mod banner;
#[cfg(not(test))]
mod bits;
#[cfg(not(test))]
mod cards;
#[cfg(not(test))]
mod deck;
#[cfg(not(test))]
mod faces;
#[cfg(not(test))]
mod frame;
#[cfg(not(test))]
mod gadgets;
#[cfg(not(test))]
mod game;
#[cfg(not(test))]
mod games;
#[cfg(not(test))]
mod home;
#[cfg(not(test))]
mod house;
#[cfg(not(test))]
mod juke;
#[cfg_attr(test, allow(dead_code))]
mod lean;
#[cfg(not(test))]
mod locks;
#[cfg(not(test))]
mod lv;
#[cfg(not(test))]
mod news;
#[cfg(not(test))]
mod own;
#[cfg(not(test))]
mod pad;
#[cfg(not(test))]
mod parts;
#[cfg(not(test))]
mod pause;
// The PC's tests use it; without the glass nothing else does.
#[cfg_attr(test, allow(dead_code))]
mod moves;
#[cfg_attr(test, allow(dead_code))]
mod rings;
#[cfg(not(test))]
mod music;
#[cfg(not(test))]
mod radio;
#[cfg(not(test))]
mod disk;
#[cfg(not(test))]
mod set;
#[cfg(not(test))]
mod sky;
#[cfg(not(test))]
mod songs;
#[cfg(not(test))]
mod stills;
#[cfg(not(test))]
mod tray;
#[cfg(not(test))]
mod store;
#[cfg_attr(test, allow(dead_code))]
mod text;
mod reveal;
#[cfg_attr(test, allow(dead_code))]
mod shelve;
mod feed;
#[cfg(not(test))]
use paint::{gif, mark, panels, paper, play, stage, tank, view, vinyl};
#[cfg(not(test))]
mod toys;
#[cfg(not(test))]
mod voice;
#[cfg(not(test))]
mod when;
#[cfg(not(test))]
mod widgets;
