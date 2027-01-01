//! What the tablet draws pixel by pixel: the stage of its home, the record player and the shapes of its
//! widgets. Only arithmetic: no LVGL, no system, no heap.
#![cfg_attr(not(test), no_std)]

pub mod gif;
pub mod mark;
pub mod mike;
pub mod panels;
pub mod paper;
pub mod play;
pub mod radio;
pub mod scene;
pub mod stage;
pub mod tank;
pub mod tuner;
pub mod vinyl;
pub mod view;
