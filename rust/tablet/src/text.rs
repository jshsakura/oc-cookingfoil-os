//! Short texts for the C side, put together on the stack. What does not fit is left out.

use core::ffi::{c_char, CStr};

#[derive(Clone, Copy)]
pub struct Text<const N: usize> {
    bytes: [u8; N],
    n: usize,
}

impl<const N: usize> Text<N> {
    pub fn new() -> Self {
        Text { bytes: [0; N], n: 0 }
    }

    /// The last byte stays zero, which ends the text for C. A letter that does not fit whole is left out.
    pub fn add(mut self, words: &[u8]) -> Self {
        let mut take = words.len().min((N - 1).saturating_sub(self.n));
        while take > 0 && words.get(take).is_some_and(|b| b & 0xc0 == 0x80) {
            take -= 1;
        }
        if let (Some(to), Some(from)) = (self.bytes.get_mut(self.n..self.n + take), words.get(..take)) {
            to.copy_from_slice(from);
            self.n += take;
        }
        self
    }

    /// At least `digits` digits, with zeroes in front.
    pub fn num(self, value: i32, digits: usize) -> Self {
        let mut out = [b'0'; 11];
        let mut left = value.unsigned_abs();
        let mut used = 0;
        for at in out.iter_mut().rev() {
            if left == 0 && used >= digits.max(1) {
                break;
            }
            *at = b'0' + (left % 10) as u8;
            left /= 10;
            used += 1;
        }
        let sign: &[u8] = if value < 0 { b"-" } else { b"" };
        self.add(sign).add(out.get(out.len() - used..).unwrap_or(&[]))
    }

    /// `form` with `value` where it has its %s or %d, and one % for each %% after it.
    pub fn form(self, form: &CStr, value: &[u8]) -> Self {
        let form = form.to_bytes();
        match form.iter().position(|&b| b == b'%') {
            Some(at) => self.add(form.get(..at).unwrap_or(&[])).add(value).plain_percent(form.get(at + 2..).unwrap_or(&[])),
            None => self.add(form),
        }
    }

    fn plain_percent(self, rest: &[u8]) -> Self {
        match rest.windows(2).position(|two| two == b"%%") {
            Some(at) => self.add(&rest[..=at]).add(&rest[at + 2..]),
            None => self.add(rest),
        }
    }

    pub fn bytes(&self) -> &[u8] {
        self.bytes.get(..self.n).unwrap_or(&[])
    }

    pub fn as_ptr(&self) -> *const c_char {
        self.bytes.as_ptr().cast()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn numbers_are_written_as_printf_would() {
        assert_eq!(Text::<16>::new().num(9, 1).add(b":").num(5, 2).bytes(), b"9:05");
        assert_eq!(Text::<16>::new().num(-12, 1).bytes(), b"-12");
        assert_eq!(Text::<16>::new().num(0, 1).bytes(), b"0");
        assert_eq!(Text::<16>::new().num(i32::MIN, 1).bytes(), b"-2147483648");
    }

    #[test]
    fn form_takes_its_value_wherever_the_language_puts_it() {
        assert_eq!(Text::<32>::new().form(c"%s left", b"3MB").bytes(), b"3MB left");
        assert_eq!(Text::<32>::new().form(c"at %d", b"7").bytes(), b"at 7");
        assert_eq!(Text::<32>::new().form(c"none", b"7").bytes(), b"none");
        assert_eq!(Text::<32>::new().form(c"odd %", b"7").bytes(), b"odd 7");
        assert_eq!(Text::<32>::new().form(c"rain %d%%", b"20").bytes(), b"rain 20%");
        assert_eq!(Text::<32>::new().form(c"%d%% rain", b"20").bytes(), b"20% rain");
    }

    #[test]
    fn too_long_a_text_ends_between_letters() {
        let t = Text::<6>::new().add("가나".as_bytes());
        assert_eq!(t.bytes(), "가".as_bytes());
        assert_eq!(t.add(b"abcd").bytes(), "가ab".as_bytes());
    }
}
