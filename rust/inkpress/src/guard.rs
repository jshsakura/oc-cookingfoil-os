//! Where a widget may send something, and what it may say in the header lines.
//!
//! Everything is looked at as it will go out. An address that two readers could take for two
//! different places is refused, not repaired.

/// The part of an address that says who is asked.
#[derive(Clone, Copy)]
pub struct Origin<'a> {
    pub https: bool,
    pub host: &'a [u8],
    pub port: u16,
}

fn same(a: &[u8], b: &[u8]) -> bool {
    a.eq_ignore_ascii_case(b)
}

/// None for anything but `http(s)://name[:port][/ or ? and more]` in plain ASCII. No user names,
/// no fragments, no IPv6.
pub fn origin(url: &[u8]) -> Option<Origin<'_>> {
    if url.iter().any(|&c| !(0x21..=0x7e).contains(&c) || matches!(c, b'\\' | b'#' | b'"' | b'<' | b'>')) {
        return None;
    }
    let at = url.windows(3).position(|w| w == b"://")?;
    let https = match &url[..at] {
        s if same(s, b"https") => true,
        s if same(s, b"http") => false,
        _ => return None,
    };
    let rest = &url[at + 3..];
    let place = &rest[..rest.iter().position(|&c| matches!(c, b'/' | b'?')).unwrap_or(rest.len())];
    let (host, port) = match place.iter().position(|&c| c == b':') {
        None => (place, if https { 443 } else { 80 }),
        Some(i) => {
            let digits = &place[i + 1..];
            if digits.is_empty() || digits.len() > 5 {
                return None;
            }
            let mut n = 0u32;
            for &d in digits {
                if !d.is_ascii_digit() {
                    return None;
                }
                n = n * 10 + u32::from(d - b'0');
            }
            (&place[..i], u16::try_from(n).ok().filter(|&n| n > 0)?)
        }
    };
    let plain = |c: &u8| c.is_ascii_alphanumeric() || matches!(c, b'-' | b'.' | b'_');
    if host.is_empty() || host.len() > 253 || !host.iter().all(plain) || matches!(host[0], b'.' | b'-') {
        return None;
    }
    Some(Origin { https, host, port })
}

/// Both say the same scheme, host and port.
pub fn same_origin(a: &[u8], b: &[u8]) -> bool {
    match (origin(a), origin(b)) {
        (Some(a), Some(b)) => a.https == b.https && a.port == b.port && same(a.host, b.host),
        _ => false,
    }
}

/// `name` is one of the outside world: not a number, not a name only a home knows.
fn public(name: &[u8]) -> bool {
    let last = match name.iter().rposition(|&c| c == b'.') {
        Some(i) => &name[i + 1..],
        None => return false,
    };
    last.len() >= 2
        && last.iter().all(|c| c.is_ascii_alphanumeric() || *c == b'-')
        && last[0].is_ascii_alphabetic()
        && ![&b"local"[..], b"lan", b"home", b"internal", b"localdomain", b"localhost", b"arpa", b"test", b"invalid"].iter().any(|n| same(last, n))
}

/// The address goes to this public host. Only over https: the certificate is what tells that a
/// name was not quietly pointed at a device in the home.
pub fn to_public(url: &[u8], host: &[u8]) -> bool {
    public(host) && matches!(origin(url), Some(o) if o.https && o.port == 443 && same(o.host, host))
}

/// Four numbers that name a computer of the outside world.
fn outside_number(host: &[u8]) -> bool {
    let (mut n, mut count) = ([0u32; 4], 0);
    for part in host.split(|&c| c == b'.') {
        if count == 4 || part.is_empty() || part.len() > 3 || !part.iter().all(u8::is_ascii_digit) || (part.len() > 1 && part[0] == b'0') {
            return false;
        }
        n[count] = part.iter().fold(0, |v, c| v * 10 + u32::from(c - b'0'));
        count += 1;
    }
    count == 4
        && n.iter().all(|&v| v < 256)
        && !matches!((n[0], n[1]), (0 | 10 | 127, _) | (100, 64..=127) | (169, 254) | (172, 16..=31) | (192, 168) | (198, 18 | 19) | (224.., _))
        && (n[0], n[1], n[2]) != (192, 0, 0)
}

/// A sound that was asked for at `from` says that it goes on at `to`: at the same server, or out in the world, but never
/// from out there into the home, nor from a safe line to one that anybody can listen to.
pub fn goes_on(from: &[u8], to: &[u8]) -> bool {
    let (Some(a), Some(b)) = (origin(from), origin(to)) else { return false };
    (b.https || !a.https) && (same(a.host, b.host) || public(b.host) || outside_number(b.host))
}

/// Header lines, one per LF. `taken` is the name of the one the system adds itself, or empty.
/// `cookie` is set only when the address is a public https host the app named. A home address
/// never carries a session.
pub fn headers(lines: &[u8], taken: &[u8], cookie: bool) -> bool {
    const OURS: [&[u8]; 8] = [b"authorization", b"proxy-authorization", b"host", b"content-length", b"transfer-encoding", b"connection", b"upgrade", b"expect"];
    if lines.is_empty() {
        return true;
    }
    lines.strip_suffix(b"\n").unwrap_or(lines).split(|&c| c == b'\n').all(|line| {
        let Some(at) = line.iter().position(|&c| c == b':') else { return false };
        let (name, value) = (&line[..at], &line[at + 1..]);
        !name.is_empty()
            && name.iter().all(|c| c.is_ascii_alphanumeric() || matches!(c, b'-' | b'_'))
            && value.first() == Some(&b' ')
            && value.iter().all(|&c| c >= 0x20 && c != 0x7f)
            && !OURS.iter().any(|n| same(name, n))
            && !(same(name, b"cookie") && !cookie)
            && !(!taken.is_empty() && same(name, taken))
    })
}

/// # Safety
/// `p` is null or a text that ends in a NUL.
unsafe fn text<'a>(p: *const u8) -> &'a [u8] {
    if p.is_null() {
        return b"";
    }
    core::ffi::CStr::from_ptr(p.cast()).to_bytes()
}

/// # Safety
/// Each is a text that ends in a NUL. The same for the others below.
#[no_mangle]
pub unsafe extern "C" fn foil_guard_url(url: *const u8) -> bool {
    origin(text(url)).is_some()
}
/// # Safety
/// See foil_guard_url.
#[no_mangle]
pub unsafe extern "C" fn foil_guard_same(a: *const u8, b: *const u8) -> bool {
    same_origin(text(a), text(b))
}
/// # Safety
/// See foil_guard_url.
#[no_mangle]
pub unsafe extern "C" fn foil_guard_public(url: *const u8, host: *const u8) -> bool {
    to_public(text(url), text(host))
}
/// # Safety
/// See foil_guard_url.
#[no_mangle]
pub unsafe extern "C" fn foil_guard_headers(lines: *const u8, taken: *const u8, cookie: bool) -> bool {
    headers(text(lines), text(taken), cookie)
}

/// # Safety
/// See foil_guard_url.
#[no_mangle]
pub unsafe extern "C" fn foil_guard_goes_on(from: *const u8, to: *const u8) -> bool {
    goes_on(text(from), text(to))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn an_address_has_one_reading() {
        let o = origin(b"HTTP://Hub.Home:8123/api?x=1").unwrap();
        assert!(!o.https && o.port == 8123 && o.host == b"Hub.Home");
        assert_eq!(origin(b"https://a.example").unwrap().port, 443);
        for bad in ["", "a.example", "ftp://a.example", "http://", "http://:80", "http://u@a.example", "http://a.example@evil.example/", "http://a.example\\@evil.example/",
            "http://a.example:0", "http://a.example:99999", "http://a.example:", "http://a.example:80:81", "http://a.example#@evil.example", "http://a.ex ample",
            "http://a.example\r\nHost: b", "http://[::1]/", "http://a%2eexample/", "://a", "http:///a", "http://-a.example", "http://h\u{f6}st.example"] {
            assert!(origin(bad.as_bytes()).is_none(), "{bad:?}");
        }
    }

    #[test]
    fn a_token_goes_to_one_place() {
        let home = b"http://192.0.2.10:8123";
        assert!(same_origin(b"http://192.0.2.10:8123/api/states", home));
        assert!(same_origin(b"https://Hub.example/x", b"https://hub.example:443"));
        for other in ["https://192.0.2.10:8123/", "http://192.0.2.10/", "http://192.0.2.100:8123/", "http://192.0.2.10:8123.evil.example/", "http://192.0.2.10:8123@evil.example/", ""] {
            assert!(!same_origin(other.as_bytes(), home), "{other}");
        }
        assert!(!same_origin(b"", b""));
    }

    #[test]
    fn a_public_host_is_no_way_into_the_home() {
        assert!(to_public(b"https://api.weather.example/v1?q=1", b"api.weather.example"));
        assert!(!to_public(b"http://api.weather.example/v1", b"api.weather.example"));
        assert!(!to_public(b"https://api.weather.example:8443/", b"api.weather.example"));
        assert!(!to_public(b"https://weather.example/", b"api.weather.example"));
        for host in ["192.0.2.1", "nas.local", "router.lan", "localhost", "hub", "nas.home", "x.internal", "0x7f000001", "10.1"] {
            let url = std::format!("https://{host}/");
            assert!(!to_public(url.as_bytes(), host.as_bytes()), "{host}");
        }
    }

    #[test]
    fn a_sound_may_lead_out_but_not_in() {
        let ok = |a: &str, b: &str| goes_on(a.as_bytes(), b.as_bytes());
        assert!(ok("https://radio.example/a", "https://cdn.example:8443/b?t=1"));
        assert!(ok("http://radio.example/a", "https://radio.example/a"));
        assert!(ok("http://192.168.0.9:8000/a", "http://192.168.0.9:9000/b"));
        assert!(ok("http://192.168.0.9:8000/a", "http://radio.example/b"));
        assert!(ok("http://radio.example/a", "http://203.1.113.5:8000/b"));
        assert!(!ok("https://radio.example/a", "http://radio.example/b"));
        for host in ["192.168.0.1", "10.0.0.1", "127.0.0.1", "172.20.0.1", "169.254.1.1", "100.100.1.1", "0.0.0.0", "nas.local", "router", "localhost", "0300.0250.0.1", "3232235521", "1.2.3", "1.2.3.4.5", "224.0.0.1", "192.168.0.256"] {
            assert!(!ok("http://radio.example/a", &std::format!("http://{host}/b")), "{host}");
        }
        assert!(!ok("http://radio.example/a", "file:///etc"));
    }

    #[test]
    fn header_lines_say_only_what_they_may() {
        assert!(headers(b"", b"", false));
        assert!(headers(b"Accept: application/json\nX-Room: 1\n", b"hue-application-key", false));
        for bad in ["Accept", "Accept: a\r\nHost: b", "Accept: a\n\nx: y", ": a", "Bad Name: a", "Accept:a", "host: b", "AUTHORIZATION: x", "Cookie: a", "Content-Length: 3", "Transfer-Encoding: chunked"] {
            assert!(!headers(bad.as_bytes(), b"", false), "{bad:?}");
        }
        assert!(!headers(b"Hue-Application-Key: x", b"hue-application-key", false));
        assert!(headers(b"Cookie: nv=abc", b"", true));
        let session = format!("Cookie: nv={}\n", "a".repeat(8192));
        assert!(headers(session.as_bytes(), b"", true));
        assert!(!headers(session.as_bytes(), b"", false));
        assert!(headers(b"COOKIE: nv=abc\nAccept: a\n", b"", true));
        assert!(!headers(b"Cookie: nv=abc\nAuthorization: x", b"", true));
        assert!(!headers(b"Host: b", b"", true));
        assert!(!headers(b"Cookie: nv=abc", b"cookie", true));
    }
}
