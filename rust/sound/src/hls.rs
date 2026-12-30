//! The lists radio stations hand out: which address comes next. Only text: whether it may be asked for is decided in
//! core/stream.c.

#[repr(C)]
#[derive(Default, Debug, Clone, Copy, PartialEq)]
pub struct Text {
    pub at: u32,
    pub size: u32, // 0: there is none
}

/// foil_list_t
#[repr(C)]
#[derive(Default, Debug)]
pub struct List {
    pub kind: i32, // KIND_*
    /// The one to go to: of a list of streams, or the next piece of one; the piece that has to come before any of them.
    pub next: Text,
    pub first: Text,
    pub number: u64,      // of this piece
    pub last: u64,        // there is
    pub ms: u32,          // it lasts
    pub again_ms: u32,    // the list is made anew after so long
    pub ended: bool,      // nothing will be added
    pub is_locked: bool,  // with a key
    pub is_break: bool,   // what is before it and what is in it do not belong together
}
pub const KIND_NONE: i32 = 0;
pub const KIND_PLAIN: i32 = 1; // addresses of streams, one of them is `next`
pub const KIND_CHOICE: i32 = 2; // the same stream in several qualities, `next` is the list of one
pub const KIND_PIECES: i32 = 3;

/// How far behind the end one begins, in pieces.
const BEHIND: u64 = 3;
/// More than this a sound does not need.
const PLENTY: u64 = 256_000;

fn lines(t: &[u8]) -> impl Iterator<Item = (usize, &[u8])> {
    let mut at = 0;
    core::iter::from_fn(move || {
        if at >= t.len() {
            return None;
        }
        let size = t[at..].iter().position(|&c| c == b'\n').unwrap_or(t.len() - at);
        let from = at;
        at += size + 1;
        Some((from, t[from..from + size].trim_ascii_end()))
    })
}

fn number(t: &[u8]) -> u64 {
    t.iter().take_while(|c| c.is_ascii_digit()).fold(0u64, |n, c| n.saturating_mul(10).saturating_add(u64::from(c - b'0')))
}
/// "9.984" to 9984.
fn thousandths(t: &[u8]) -> u32 {
    let point = t.iter().position(|&c| c == b'.');
    let mut ms = number(t).min(3600) * 1000;
    if let Some(p) = point {
        let mut each = 100;
        for c in t[p + 1..].iter().take(3).take_while(|c| c.is_ascii_digit()) {
            ms += u64::from(c - b'0') * each;
            each /= 10;
        }
    }
    ms as u32
}

/// `name=` of a line of such things, and where it is in it; a quoted one without its quotes.
fn value<'a>(line: &'a [u8], name: &[u8]) -> Option<(usize, &'a [u8])> {
    let mut at = line.iter().position(|&c| c == b':')? + 1;
    while at < line.len() {
        let equals = at + line[at..].iter().position(|&c| c == b'=')?;
        let (key, from) = (line[at..equals].trim_ascii(), equals + 1);
        let quoted = line.get(from) == Some(&b'"');
        let from = from + usize::from(quoted);
        let size = line[from..].iter().position(|&c| c == if quoted { b'"' } else { b',' }).unwrap_or(line.len() - from);
        if key == name {
            return Some((from, &line[from..from + size]));
        }
        at = from + size + usize::from(quoted);
        at += line.get(at..)?.iter().position(|&c| c == b',')? + 1;
    }
    None
}

fn starts(t: &[u8], with: &[u8]) -> bool {
    t.len() >= with.len() && t[..with.len()].eq_ignore_ascii_case(with)
}
fn has(t: &[u8], what: &[u8]) -> bool {
    t.windows(what.len()).any(|w| w == what)
}
fn text(at: usize, t: &[u8]) -> Text {
    Text { at: at as u32, size: t.len() as u32 }
}

/// Is this the beginning of a list?
pub fn is_list(t: &[u8]) -> bool {
    let t = t.strip_prefix(b"\xef\xbb\xbf").unwrap_or(t).trim_ascii_start();
    starts(t, b"#EXTM3U") || starts(t, b"[playlist]") || starts(t, b"http://") || starts(t, b"https://")
}

/// `before`: the last piece that was played, if there was one.
pub fn read(t: &[u8], before: Option<u64>) -> List {
    let mut l = List::default();
    if !is_list(t) {
        return l;
    }
    if has(t, b"#EXT-X-STREAM-INF") {
        choose(t, &mut l);
    } else if has(t, b"#EXT-X-TARGETDURATION") || has(t, b"#EXTINF") && has(t, b"#EXT-X-") {
        pieces(t, before, &mut l);
    } else {
        for (at, line) in lines(t) {
            let from = if starts(line, b"File") { line.iter().position(|&c| c == b'=').map_or(0, |i| i + 1) } else { 0 };
            if starts(&line[from..], b"http://") || starts(&line[from..], b"https://") {
                l.kind = KIND_PLAIN;
                l.next = text(at + from, &line[from..]);
                break;
            }
        }
    }
    l
}

/// The best one that is not more than a sound needs, and one without a picture before one with it.
fn choose(t: &[u8], l: &mut List) {
    let mut best = None;
    let mut waiting: Option<(u64, u64, &[u8])> = None;
    for (at, line) in lines(t) {
        if starts(line, b"#EXT-X-STREAM-INF:") {
            let width = value(line, b"BANDWIDTH").map_or(0, |(_, v)| number(v));
            let codecs = value(line, b"CODECS").map_or(&b""[..], |(_, v)| v);
            let seen = value(line, b"RESOLUTION").is_some() || has(codecs, b"avc") || has(codecs, b"hvc") || has(codecs, b"hev");
            // Sound that is packed in another way than is understood here.
            let odd = has(codecs, b"ac-3") || has(codecs, b"ec-3") || has(codecs, b"opus") || has(codecs, b"fLaC");
            let halved = has(codecs, b"mp4a.40.5") || has(codecs, b"mp4a.40.29");
            let group = value(line, b"AUDIO").map_or(&b""[..], |(_, v)| v);
            let worth = if width <= PLENTY { PLENTY + width } else { PLENTY - (width / 1000).min(PLENTY) };
            waiting = Some((u64::from(!odd) << 2 | u64::from(!seen) << 1 | u64::from(!halved), worth, group));
        } else if !line.is_empty() && line[0] != b'#' {
            if let Some((sort, worth, group)) = waiting.take() {
                if best.is_none_or(|(s, w, _, _)| (sort, worth) > (s, w)) {
                    best = Some((sort, worth, text(at, line), group));
                }
            }
        }
    }
    let Some((_, _, next, group)) = best else { return };
    l.kind = KIND_CHOICE;
    l.next = next;
    if group.is_empty() {
        return;
    }
    // Its sound may have a list of its own.
    let mut is_chosen = false;
    for (at, line) in lines(t).filter(|(_, line)| starts(line, b"#EXT-X-MEDIA:")) {
        let is = |name: &[u8], what: &[u8]| value(line, name).is_some_and(|(_, v)| v == what);
        if !is(b"TYPE", b"AUDIO") || !is(b"GROUP-ID", group) || is_chosen {
            continue;
        }
        if let Some((from, v)) = value(line, b"URI") {
            l.next = text(at + from, v);
            is_chosen = is(b"DEFAULT", b"YES");
        }
    }
}

fn pieces(t: &[u8], before: Option<u64>, l: &mut List) {
    l.kind = KIND_PIECES;
    l.again_ms = 10_000;
    let (mut first, mut count) = (0, 0u64);
    for (_, line) in lines(t) {
        if starts(line, b"#EXT-X-MEDIA-SEQUENCE:") {
            first = number(&line[22..]);
        } else if starts(line, b"#EXT-X-TARGETDURATION:") {
            l.again_ms = thousandths(&line[22..]).max(1000);
        } else if starts(line, b"#EXT-X-ENDLIST") {
            l.ended = true;
        } else if !line.is_empty() && line[0] != b'#' {
            count += 1;
        }
    }
    if count == 0 {
        return;
    }
    let first = first.min(u64::MAX - count);
    l.last = first + count - 1;
    // One that was left far behind, or that counts anew, is taken up near its end again.
    let from = match before {
        Some(b) if b >= first.saturating_sub(1) && b <= l.last && b < u64::MAX => b + 1,
        _ if l.ended => first,
        _ => (l.last + 1).saturating_sub(BEHIND).max(first),
    };
    let jumped = before.is_some_and(|b| b.wrapping_add(1) != from);
    let (mut n, mut ms, mut locked, mut odd, mut broken) = (first, 0, false, false, false);
    for (at, line) in lines(t) {
        if starts(line, b"#EXTINF:") {
            ms = thousandths(&line[8..]);
        } else if starts(line, b"#EXT-X-KEY:") {
            locked = value(line, b"METHOD").is_some_and(|(_, v)| v != b"NONE");
        } else if starts(line, b"#EXT-X-BYTERANGE") {
            odd = true;
        } else if starts(line, b"#EXT-X-DISCONTINUITY") && !starts(line, b"#EXT-X-DISCONTINUITY-SEQUENCE") {
            broken = true;
        } else if starts(line, b"#EXT-X-MAP:") {
            l.first = value(line, b"URI").map_or(Text::default(), |(from, v)| text(at + from, v));
        } else if !line.is_empty() && line[0] != b'#' {
            if n == from {
                (l.next, l.number, l.ms) = (text(at, line), n, ms);
                (l.is_locked, l.is_break) = (locked || odd, broken || jumped);
                return;
            }
            (n, odd, broken) = (n + 1, false, false);
        }
    }
}

/// The address of `to`, seen from `from`. Its size, or 0 when there is no room.
pub fn join(from: &[u8], to: &[u8], out: &mut [u8]) -> usize {
    let mut n = 0;
    let mut put = |t: &[u8], n: &mut usize| match out.get_mut(*n..*n + t.len()) {
        Some(o) => {
            o.copy_from_slice(t);
            *n += t.len();
            true
        }
        None => false,
    };
    let scheme = to.iter().take_while(|c| c.is_ascii_alphanumeric()).count();
    if scheme > 0 && to[scheme..].starts_with(b"://") {
        return if put(to, &mut n) { n } else { 0 };
    }
    let Some(colon) = from.windows(3).position(|w| w == b"://") else { return 0 };
    let host = colon + 3 + from[colon + 3..].iter().position(|c| matches!(c, b'/' | b'?')).unwrap_or(from.len() - colon - 3);
    let path = host + from[host..].iter().position(|&c| c == b'?').unwrap_or(from.len() - host);
    let folder = from[..path].iter().rposition(|&c| c == b'/').filter(|&i| i >= host);
    let good = if to.starts_with(b"//") {
        put(&from[..colon + 1], &mut n) && put(to, &mut n)
    } else if to.starts_with(b"/") {
        put(&from[..host], &mut n) && put(to, &mut n)
    } else if to.starts_with(b"?") {
        put(&from[..path], &mut n) && put(to, &mut n)
    } else {
        let (mut up, mut to) = (folder.unwrap_or(host), to);
        while let Some(rest) = to.strip_prefix(b"../").or(to.strip_prefix(b"./")) {
            if to[1] == b'.' {
                up = from[host..up.max(host)].iter().rposition(|&c| c == b'/').map_or(host, |i| host + i);
            }
            to = rest;
        }
        put(&from[..up], &mut n) && put(b"/", &mut n) && put(to, &mut n)
    };
    if good { n } else { 0 }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn of<'a>(t: &'a [u8], x: Text) -> &'a str {
        std::str::from_utf8(&t[x.at as usize..][..x.size as usize]).unwrap()
    }

    #[test]
    fn plain_lists() {
        let pls = b"[playlist]\r\nNumberOfEntries=1\r\nFile1=https://live.example/a.m3u8?token=x=1\r\nTitle1=One\r\n";
        let l = read(pls, None);
        assert_eq!((l.kind, of(pls, l.next)), (KIND_PLAIN, "https://live.example/a.m3u8?token=x=1"));
        let m3u = b"\xef\xbb\xbf#EXTM3U\n#EXTINF:-1,One\nhttp://radio.example:8000/one\n";
        let l = read(m3u, None);
        assert_eq!((l.kind, of(m3u, l.next)), (KIND_PLAIN, "http://radio.example:8000/one"));
        assert_eq!(read(b"<html>", None).kind, KIND_NONE);
        assert_eq!(read(b"", None).kind, KIND_NONE);
    }

    #[test]
    fn the_best_that_is_only_sound() {
        let t = b"#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=64000,CODECS=\"mp4a.40.5\"\nlow.m3u8\n#EXT-X-STREAM-INF:PROGRAM-ID=1,BANDWIDTH=146000,CODECS=\"mp4a.40.2\"\nmid.m3u8?x=1\n#EXT-X-STREAM-INF:BANDWIDTH=2146000,CODECS=\"avc1.4d401f,mp4a.40.2\",RESOLUTION=1280x720\nhigh.m3u8\n#EXT-X-STREAM-INF:BANDWIDTH=900000,CODECS=\"mp4a.40.2\"\nmuch.m3u8\n";
        let l = read(t, None);
        assert_eq!((l.kind, of(t, l.next)), (KIND_CHOICE, "mid.m3u8?x=1"));
        let t = b"#EXTM3U\n#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"a\",NAME=\"x, y\",DEFAULT=YES,URI=\"sound/a.m3u8\"\n#EXT-X-STREAM-INF:BANDWIDTH=2000000,AUDIO=\"a\",RESOLUTION=1x1\nall.m3u8\n";
        let l = read(t, None);
        assert_eq!((l.kind, of(t, l.next)), (KIND_CHOICE, "sound/a.m3u8"));
    }

    static LIVE: &[u8] = b"#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-TARGETDURATION:10\n#EXT-X-MEDIA-SEQUENCE:100\n#EXTINF:9.984,\na100.ts\n#EXTINF:9.984,\na101.ts\n#EXTINF:9.9,\na102.ts\n#EXT-X-DISCONTINUITY\n#EXTINF:4,\na103.ts\n#EXTINF:10,\na104.ts\n";

    #[test]
    fn piece_after_piece() {
        let l = read(LIVE, None);
        assert_eq!((l.kind, of(LIVE, l.next), l.number, l.ms, l.last, l.again_ms, l.ended), (KIND_PIECES, "a102.ts", 102, 9900, 104, 10000, false));
        let l = read(LIVE, Some(102));
        assert_eq!((of(LIVE, l.next), l.number, l.is_break, l.ms), ("a103.ts", 103, true, 4000));
        let l = read(LIVE, Some(103));
        assert_eq!((l.number, l.is_break), (104, false));
        assert_eq!(read(LIVE, Some(104)).next.size, 0, "nothing new yet");
        assert_eq!(read(LIVE, Some(99)).number, 100);
        assert_eq!((read(LIVE, Some(20)).number, read(LIVE, Some(20)).is_break), (102, true), "left behind");
        assert_eq!(read(LIVE, Some(9000)).number, 102, "it counts anew");
    }

    #[test]
    fn whole_ones_and_locked_ones() {
        let t = b"#EXTM3U\n#EXT-X-TARGETDURATION:4\n#EXT-X-MAP:URI=\"init.mp4\"\n#EXTINF:4,\n1.m4s\n#EXT-X-KEY:METHOD=AES-128,URI=\"k\"\n#EXTINF:4,\n2.m4s\n#EXT-X-ENDLIST\n";
        let l = read(t, None);
        assert_eq!((of(t, l.first), of(t, l.next), l.ended, l.is_locked), ("init.mp4", "1.m4s", true, false));
        assert!(read(t, Some(0)).is_locked);
        assert_eq!(read(t, Some(1)).next.size, 0);
    }

    #[test]
    fn addresses() {
        let to = |from: &str, to: &str| {
            let mut out = [0; 200];
            let n = join(from.as_bytes(), to.as_bytes(), &mut out);
            String::from_utf8(out[..n].to_vec()).unwrap()
        };
        let from = "https://live.example:444/a/b/list.m3u8?token=/x/";
        assert_eq!(to(from, "1.ts?y"), "https://live.example:444/a/b/1.ts?y");
        assert_eq!(to(from, "../1.ts"), "https://live.example:444/a/1.ts");
        assert_eq!(to(from, "../../../1.ts"), "https://live.example:444/1.ts");
        assert_eq!(to(from, "/1.ts"), "https://live.example:444/1.ts");
        assert_eq!(to(from, "//cdn.example/1.ts"), "https://cdn.example/1.ts");
        assert_eq!(to(from, "http://cdn.example/1.ts"), "http://cdn.example/1.ts");
        assert_eq!(to(from, "?z"), "https://live.example:444/a/b/list.m3u8?z");
        assert_eq!(to("https://live.example", "1.ts"), "https://live.example/1.ts");
        assert_eq!(to(from, &"x".repeat(300)), "");
    }

    #[test]
    fn damage_does_no_harm() {
        let mut seed = 7u32;
        for _ in 0..20000 {
            let mut bad = LIVE.to_vec();
            for _ in 0..12 {
                seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
                let n = bad.len();
                bad[(seed >> 8) as usize % n] = b"\n#:,=\"9.X-"[(seed >> 4) as usize % 10];
            }
            read(&bad, Some(u64::from(seed)));
            read(&bad, None);
        }
        let t = b"#EXTM3U\n#EXT-X-TARGETDURATION:99999999999999999999999\n#EXT-X-MEDIA-SEQUENCE:99999999999999999999999\n#EXTINF:9\na\n#EXTINF:9\nb\n";
        read(t, Some(u64::MAX));
        read(t, None);
    }
}
