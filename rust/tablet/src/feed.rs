//! RSS and Atom to stories, for core/hub_feed.c. What comes in was written by strangers: nothing here
//! trusts it to be whole, and what goes out is plain text.

pub const TITLE: usize = 160;
pub const LINK: usize = 300;

/// One story. The C side has the same struct (core/feed.h).
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Story {
    pub title: [u8; TITLE],
    pub link: [u8; LINK],
    pub image: [u8; LINK],
    /// Seconds since 1970, or 0.
    pub when: i64,
    /// Where its text begins in the pool. It ends with a NUL.
    pub text: u32,
}

fn find(all: &[u8], what: &[u8], from: usize) -> Option<usize> {
    all.get(from..)?.windows(what.len()).position(|w| w.eq_ignore_ascii_case(what)).map(|at| from + at)
}

/// The next `<name ...>` from `from` on: where it begins, where it ends, and whether it closes itself.
fn open(all: &[u8], name: &[u8], from: usize) -> Option<(usize, usize, bool)> {
    let mut at = from;
    loop {
        at = at + all.get(at..)?.iter().position(|&b| b == b'<')?;
        if all.get(at..)?.starts_with(b"<![CDATA[") {
            at = find(all, b"]]>", at)?;
            continue;
        }
        let rest = all.get(at + 1..)?;
        let is_it = rest.len() > name.len() && rest[..name.len()].eq_ignore_ascii_case(name) && matches!(rest[name.len()], b'>' | b'/' | b' ' | b'\n' | b'\r' | b'\t');
        if is_it {
            let end = at + all.get(at..)?.iter().position(|&b| b == b'>')?;
            return Some((at, end + 1, all[end - 1] == b'/'));
        }
        at += 1;
    }
}

/// What stands between `<name>` and `</name>`.
fn inside<'a>(all: &'a [u8], name: &[u8]) -> Option<&'a [u8]> {
    let (_, from, closed) = open(all, name, 0)?;
    if closed {
        return Some(&[]);
    }
    let mut at = from;
    loop {
        at = at + all.get(at..)?.iter().position(|&b| b == b'<')?;
        if all.get(at..)?.starts_with(b"<![CDATA[") {
            at = find(all, b"]]>", at)?;
        } else if all.get(at..)?.starts_with(b"</") && all.get(at + 2..at + 2 + name.len())?.eq_ignore_ascii_case(name) {
            return all.get(from..at);
        } else {
            at += 1;
        }
    }
}

/// The value of an attribute of a tag.
fn attribute<'a>(tag: &'a [u8], name: &[u8]) -> Option<&'a [u8]> {
    let mut from = 0;
    loop {
        let at = find(tag, name, from)?;
        from = at + name.len();
        if at == 0 || !tag[at - 1].is_ascii_whitespace() {
            continue;
        }
        let mut rest = tag.get(from..)?;
        while let [b' ' | b'\n' | b'\r' | b'\t', more @ ..] = rest {
            rest = more;
        }
        let [b'=', more @ ..] = rest else { continue };
        rest = more;
        while let [b' ' | b'\n' | b'\r' | b'\t', more @ ..] = rest {
            rest = more;
        }
        let [quote @ (b'"' | b'\''), more @ ..] = rest else { continue };
        return more.get(..more.iter().position(|b| b == quote)?);
    }
}

/// A place to write text to that never ends within a letter.
struct Page<'a> {
    out: &'a mut [u8],
    n: usize,
    /// Space, or a new line, that is owed before the next letter.
    owed: u8,
}
impl Page<'_> {
    fn put(&mut self, letter: &[u8]) -> bool {
        let gap: &[u8] = match (self.n, self.owed) {
            (0, _) | (_, 0) => b"",
            (_, 1) => b" ",
            (_, 2) => b"\n",
            _ => b"\n\n",
        };
        if self.n + gap.len() + letter.len() + 1 > self.out.len() {
            return false;
        }
        for &b in gap.iter().chain(letter) {
            self.out[self.n] = b;
            self.n += 1;
        }
        self.owed = 0;
        true
    }
    fn owe(&mut self, what: u8) {
        self.owed = self.owed.max(what);
    }
    fn end(&mut self) {
        if let Some(last) = self.out.get_mut(self.n) {
            *last = 0;
        }
    }
}

/// An entity such as `&amp;`: the letter it stands for and how long it is.
fn entity(at: &[u8]) -> Option<(u32, usize)> {
    let end = at.iter().take(10).position(|&b| b == b';')?;
    let name = at.get(1..end)?;
    let letter = match name {
        b"amp" => '&' as u32,
        b"lt" => '<' as u32,
        b"gt" => '>' as u32,
        b"quot" => '"' as u32,
        b"apos" | b"lsquo" | b"rsquo" => '\'' as u32,
        b"ldquo" | b"rdquo" => '"' as u32,
        b"nbsp" => ' ' as u32,
        b"hellip" => 0x2026,
        b"middot" => 0xb7,
        b"ndash" | b"mdash" => '-' as u32,
        [b'#', b'x' | b'X', hex @ ..] => u32::from_str_radix(core::str::from_utf8(hex).ok()?, 16).ok()?,
        [b'#', digits @ ..] => core::str::from_utf8(digits).ok()?.parse().ok()?,
        _ => return None,
    };
    Some((letter, end + 1))
}

/// The letter that begins here, and how many bytes it takes. A broken one is None and one byte.
fn letter(at: &[u8]) -> (Option<char>, usize) {
    let long = match at.first() {
        Some(0..=0x7f) => 1,
        Some(0xc2..=0xdf) => 2,
        Some(0xe0..=0xef) => 3,
        Some(0xf0..=0xf4) => 4,
        _ => return (None, 1),
    };
    match at.get(..long).and_then(|b| core::str::from_utf8(b).ok()).and_then(|s| s.chars().next()) {
        Some(c) => (Some(c), long),
        None => (None, 1),
    }
}

/// XML's own wrapping off: CDATA as it stands, anything else with its entities read. Done in place, as it only gets shorter.
fn unwrap(all: &mut [u8]) -> &mut [u8] {
    let (mut from, mut to) = (0, 0);
    let mut raw = false;
    while from < all.len() {
        let rest = &all[from..];
        if !raw && rest.starts_with(b"<![CDATA[") {
            (raw, from) = (true, from + 9);
        } else if raw && rest.starts_with(b"]]>") {
            (raw, from) = (false, from + 3);
        } else if let (false, b'&', Some((c, long))) = (raw, rest[0], entity(rest)) {
            let mut buffer = [0; 4];
            let bytes = char::from_u32(c).unwrap_or(' ').encode_utf8(&mut buffer).as_bytes();
            // "&#9;" is the shortest there is and never becomes more than it was.
            let n = bytes.len().min(long);
            all[to..to + n].copy_from_slice(&bytes[..n]);
            (from, to) = (from + long, to + n);
        } else {
            all[to] = all[from];
            (from, to) = (from + 1, to + 1);
        }
    }
    &mut all[..to]
}

/// HTML to words: no tags, no scripts, a line for a line and an empty one between paragraphs.
fn words(html: &[u8], page: &mut Page) {
    let mut at = 0;
    while at < html.len() {
        let rest = &html[at..];
        if rest[0] == b'<' {
            if rest.starts_with(b"<!--") {
                at = find(html, b"-->", at).map_or(html.len(), |e| e + 3);
                continue;
            }
            let Some(end) = rest.iter().position(|&b| b == b'>') else { return };
            let tag = &rest[1..end];
            let name = tag.strip_prefix(b"/").unwrap_or(tag);
            let name = &name[..name.iter().position(|b| !b.is_ascii_alphanumeric()).unwrap_or(name.len())];
            let is = |list: &[&[u8]]| list.iter().any(|n| name.eq_ignore_ascii_case(n));
            if is(&[b"script", b"style", b"svg", b"figcaption"]) && tag[0] != b'/' && !tag.ends_with(b"/") {
                let mut close = [0; 14];
                close[..2].copy_from_slice(b"</");
                close[2..2 + name.len()].copy_from_slice(name);
                at = find(html, &close[..2 + name.len()], at + end).unwrap_or(html.len());
                continue;
            }
            if is(&[b"p", b"div", b"h1", b"h2", b"h3", b"h4", b"blockquote", b"ul", b"ol", b"figure", b"table", b"section"]) {
                page.owe(3);
            } else if is(&[b"br", b"li", b"tr", b"hr"]) {
                page.owe(2);
            }
            at += end + 1;
            continue;
        }
        let (c, long) = match entity(rest) {
            Some((c, long)) if rest[0] == b'&' => (char::from_u32(c), long),
            _ => letter(rest),
        };
        at += long;
        match c {
            Some(c) if c.is_whitespace() => page.owe(1),
            // Joiners, marks that only change the letter before, and pictures: the typeface has none of them.
            None | Some('\0'..='\u{1f}' | '\u{7f}'..='\u{9f}' | '\u{200b}'..='\u{200f}' | '\u{2028}'..='\u{202e}' | '\u{fe00}'..='\u{fe0f}' | '\u{feff}' | '\u{fffd}' | '\u{10000}'..) => {}
            Some(c) => {
                let mut buffer = [0; 4];
                if !page.put(c.encode_utf8(&mut buffer).as_bytes()) {
                    return;
                }
            }
        }
    }
}

fn into(html: &[u8], out: &mut [u8]) -> usize {
    out[0] = 0;
    let mut page = Page { out, n: 0, owed: 0 };
    words(html, &mut page);
    page.end();
    let n = page.n;
    // A title is one line.
    for b in &mut out[..n] {
        if *b == b'\n' {
            *b = b' ';
        }
    }
    n
}

/// An address, whole or not at all: http or https, and nothing in it that does not belong.
fn address(from: &[u8], out: &mut [u8; LINK]) -> bool {
    out[0] = 0;
    let mut n = 0;
    let mut at = from.trim_ascii();
    while let [b, rest @ ..] = at {
        let (b, rest) = if at.starts_with(b"&amp;") { (b'&', &at[5..]) } else { (*b, rest) };
        if n + 1 >= out.len() || b <= b' ' || b == 0x7f || matches!(b, b'"' | b'<' | b'>' | b'\\') {
            out[0] = 0;
            return false;
        }
        out[n] = b;
        n += 1;
        at = rest;
    }
    out[n] = 0;
    let good = out[..n].starts_with(b"https://") || out[..n].starts_with(b"http://");
    if !good {
        out[0] = 0;
    }
    good
}

fn number(text: &[u8]) -> Option<i64> {
    if text.is_empty() || text.len() > 4 {
        return None;
    }
    text.iter().try_fold(0, |all, b| b.is_ascii_digit().then(|| all * 10 + (b - b'0') as i64))
}

fn seconds(year: i64, month: i64, day: i64, time: &[u8], zone: &[u8]) -> Option<i64> {
    let mut parts = time.split(|&b| b == b':');
    let hour = number(parts.next()?)?;
    let minute = number(parts.next()?)?;
    let second = parts.next().and_then(|s| number(s.get(..2)?)).unwrap_or(0);
    if !(1970..2200).contains(&year) || !(1..=12).contains(&month) || !(1..=31).contains(&day) || hour > 24 || minute > 59 || second > 60 {
        return None;
    }
    // Days since 1970, with the year beginning in March.
    let (y, m) = if month > 2 { (year, month - 3) } else { (year - 1, month + 9) };
    let era = y / 400;
    let of_era = y - era * 400;
    let days = era * 146097 + of_era * 365 + of_era / 4 - of_era / 100 + (153 * m + 2) / 5 + day - 1 - 719468;
    let digits = |at: usize| number(zone.get(at..at + 2)?);
    let off = match zone.first() {
        Some(sign @ (b'+' | b'-')) => {
            let minutes = digits(1)? * 60 + digits(if zone.get(3) == Some(&b':') { 4 } else { 3 }).unwrap_or(0);
            if *sign == b'+' { minutes } else { -minutes }
        }
        _ => 0,
    };
    Some(days * 86400 + hour * 3600 + (minute - off) * 60 + second)
}

/// "Mon, 27 Dec 2026 06:38:42 GMT" or "2026-12-27T15:38:42+09:00".
fn date(text: &[u8]) -> i64 {
    let text = text.trim_ascii();
    let iso = || {
        let mut day = text.get(..10)?.split(|&b| b == b'-');
        let (y, m, d) = (number(day.next()?)?, number(day.next()?)?, number(day.next()?)?);
        let time = text.get(11..19).unwrap_or(b"00:00:00");
        let rest = text.get(19..).unwrap_or(b"");
        let zone = rest.iter().position(|b| matches!(b, b'+' | b'-')).map_or(&b""[..], |at| &rest[at..]);
        seconds(y, m, d, time, zone)
    };
    let mail = || {
        const MONTHS: &[u8] = b"JanFebMarAprMayJunJulAugSepOctNovDec";
        let mut parts = text.split(|b| matches!(b, b' ' | b',')).filter(|p| !p.is_empty());
        let mut first = parts.next()?;
        if !first[0].is_ascii_digit() {
            first = parts.next()?;
        }
        let day = number(first)?;
        let name = parts.next()?.get(..3)?;
        let month = MONTHS.chunks(3).position(|m| m.eq_ignore_ascii_case(name))? as i64 + 1;
        let year = number(parts.next()?)?;
        seconds(year, month, day, parts.next()?, parts.next().unwrap_or(b""))
    };
    iso().or_else(mail).unwrap_or(0)
}

/// The picture that belongs to a story.
fn image(item: &[u8], html: &[u8], out: &mut [u8; LINK]) {
    for (name, sure) in [(&b"media:content"[..], false), (b"media:thumbnail", true), (b"enclosure", false)] {
        let mut from = 0;
        while let Some((at, end, _)) = open(item, name, from) {
            let tag = &item[at..end];
            let is_image = sure || attribute(tag, b"medium") == Some(b"image") || attribute(tag, b"type").is_some_and(|t| t.starts_with(b"image/"));
            if is_image && attribute(tag, b"url").is_some_and(|url| address(url, out)) {
                return;
            }
            from = end;
        }
    }
    if let Some((at, end, _)) = open(html, b"img", 0) {
        if attribute(&html[at..end], b"src").is_some_and(|url| address(url, out)) {
            return;
        }
    }
    out[0] = 0;
}

fn link(item: &[u8], out: &mut [u8; LINK]) {
    let mut from = 0;
    while let Some((at, end, _)) = open(item, b"link", from) {
        let tag = &item[at..end];
        let main = attribute(tag, b"rel").is_none_or(|rel| rel == b"alternate");
        if main && attribute(tag, b"href").is_some_and(|url| address(url, out)) {
            return;
        }
        from = end;
    }
    let text = inside(item, b"link").unwrap_or(b"").trim_ascii();
    let text = text.strip_prefix(b"<![CDATA[").and_then(|t| t.strip_suffix(b"]]>")).unwrap_or(text);
    address(text, out);
}

/// The parts of `item` one of `names` holds, unwrapped into `scratch`.
fn part<'a>(item: &[u8], names: &[&[u8]], scratch: &'a mut [u8]) -> &'a [u8] {
    let found = names.iter().find_map(|name| inside(item, name).filter(|t| !t.trim_ascii().is_empty())).unwrap_or(b"");
    let n = found.len().min(scratch.len());
    scratch[..n].copy_from_slice(&found[..n]);
    unwrap(&mut scratch[..n])
}

fn head(text: &[u8]) -> Option<usize> {
    [&b"item"[..], b"entry"].iter().filter_map(|name| open(text, name, 0).map(|o| o.0)).min()
}

/// Reads a feed. None when it is none. `scratch` is for one part of a story at a time.
pub fn read(text: &[u8], out: &mut [Story], pool: &mut [u8], name: &mut [u8], scratch: &mut [u8]) -> Option<usize> {
    let start = text.get(..text.len().min(2000))?;
    [&b"rss"[..], b"feed", b"rdf:RDF"].iter().find(|n| open(start, n, 0).is_some())?;
    let first = head(text).unwrap_or(text.len());
    into(part(&text[..first], &[b"title"], scratch), name);
    let (mut at, mut count, mut used) = (first, 0, 0);
    let share = pool.len() / out.len().max(1);
    for story in out.iter_mut() {
        let mut next = None;
        for kind in [&b"item"[..], b"entry"] {
            if let Some((begins, from, false)) = open(text, kind, at) {
                next = Some((kind, begins, from)).filter(|n| next.is_none_or(|(_, b, _)| n.1 < b)).or(next);
            }
        }
        let Some((_, begins, _)) = next else { break };
        let kind = next.map_or(&b"item"[..], |n| n.0);
        // One that was cut off at the end of what was fetched is left out.
        let Some(item) = inside(&text[begins..], kind) else { break };
        at = begins + item.len();
        into(part(item, &[b"title"], scratch), &mut story.title);
        link(item, &mut story.link);
        story.when = [&b"pubDate"[..], b"published", b"updated", b"dc:date"].iter().find_map(|n| inside(item, n)).map_or(0, date);
        story.text = used as u32;
        let Some(room) = pool.get_mut(used..(used + share).min(pool.len())).filter(|r| r.len() > 1) else { break };
        let mut page = Page { out: room, n: 0, owed: 0 };
        words(part(item, &[b"description", b"summary"], scratch), &mut page);
        let short = page.n;
        let body = part(item, &[b"content:encoded", b"content"], scratch);
        image(item, body, &mut story.image);
        if !body.is_empty() {
            page.owe(3);
            words(body, &mut page);
        } else if story.image[0] == 0 {
            image(b"", part(item, &[b"description"], scratch), &mut story.image);
        }
        page.end();
        // Many begin the story with the very summary that was given.
        let (note, rest) = page.out[..page.n].split_at(short);
        let rest = rest.trim_ascii_start();
        if short > 0 && rest.starts_with(&note[..short.min(60)]) {
            let (from, long) = (page.n - rest.len(), rest.len());
            page.out.copy_within(from..from + long, 0);
            page.n = long;
            page.end();
        }
        used += page.n + 1;
        if story.title[0] != 0 {
            count += 1;
        } else {
            break;
        }
    }
    Some(count)
}

/// The feed a web page names, as it is written there: it may be only the end of an address.
pub fn named(html: &[u8]) -> Option<&[u8]> {
    let mut from = 0;
    while let Some((at, end, _)) = open(html, b"link", from) {
        let tag = &html[at..end];
        let is_feed = attribute(tag, b"type").is_some_and(|t| t.eq_ignore_ascii_case(b"application/rss+xml") || t.eq_ignore_ascii_case(b"application/atom+xml"));
        if is_feed {
            if let Some(url) = attribute(tag, b"href") {
                return Some(url);
            }
        }
        from = end;
    }
    None
}

#[cfg(not(test))]
mod door {
    use super::*;
    use core::slice::{from_raw_parts, from_raw_parts_mut};

    /// How many stories were read, or -1 when it is no feed.
    /// # Safety
    /// Every pointer holds as much as the number beside it says; `name` holds 64.
    #[no_mangle]
    unsafe extern "C" fn foil_feed_read(text: *const u8, size: usize, out: *mut Story, most: usize, pool: *mut u8, room: usize, name: *mut u8, scratch: *mut u8, scratch_size: usize) -> i32 {
        let read = read(from_raw_parts(text, size), from_raw_parts_mut(out, most), from_raw_parts_mut(pool, room), from_raw_parts_mut(name, 64), from_raw_parts_mut(scratch, scratch_size));
        read.map_or(-1, |n| n as i32)
    }
    /// # Safety
    /// As above.
    #[no_mangle]
    unsafe extern "C" fn foil_feed_named(html: *const u8, size: usize, out: *mut u8, room: usize) -> bool {
        let Some(url) = named(from_raw_parts(html, size)).filter(|url| url.len() < room) else { return false };
        let out = from_raw_parts_mut(out, room);
        out[..url.len()].copy_from_slice(url);
        out[url.len()] = 0;
        true
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const EMPTY: Story = Story { title: [0; TITLE], link: [0; LINK], image: [0; LINK], when: 0, text: 0 };
    fn c(text: &[u8]) -> &str {
        core::str::from_utf8(&text[..text.iter().position(|&b| b == 0).unwrap()]).unwrap()
    }
    struct Got {
        stories: Vec<Story>,
        pool: Vec<u8>,
        name: [u8; 64],
    }
    impl Got {
        fn text(&self, i: usize) -> &str {
            c(&self.pool[self.stories[i].text as usize..])
        }
    }
    fn got(text: &[u8], pool: usize) -> Option<Got> {
        let mut g = Got { stories: vec![EMPTY; 10], pool: vec![0; pool], name: [0; 64] };
        let mut scratch = vec![0; 65536];
        let n = read(text, &mut g.stories, &mut g.pool, &mut g.name, &mut scratch)?;
        g.stories.truncate(n);
        Some(g)
    }

    const RSS: &str = r#"<?xml version="1.0"?><rss version="2.0"><channel><title><![CDATA[게임 & 뉴스]]></title><image><url>x</url><title>no</title></image>
<item><title><![CDATA[첫 글 <b>굵게</b> 😀]]></title><description><![CDATA[짧은 요약입니다.]]></description><link>https://example.com/a?x=1&amp;y=2</link>
<pubDate>Sun, 27 Dec 2026 06:38:42 GMT</pubDate><media:content url="https://example.com/a.webp" medium="image"/>
<content:encoded><![CDATA[<p>첫&nbsp;문단 &amp; 끝</p><script>if (a < b) alert("x")</script><!-- <p>숨김</p> --><p>둘째<br>줄 &#44032;</p>]]></content:encoded></item>
<item><title>Tom &amp;amp; Jerry</title><description>&lt;p&gt;Hello &lt;img src=&quot;https://example.org/i.jpg&quot;&gt; there&lt;/p&gt;</description><link>javascript:alert(1)</link><pubDate>27 Dec 2026 15:38 +0900</pubDate></item>
</channel></rss>"#;

    #[test]
    fn rss_becomes_plain_text() {
        let g = got(RSS.as_bytes(), 60000).unwrap();
        assert_eq!((c(&g.name), g.stories.len()), ("게임 & 뉴스", 2));
        let s = &g.stories[0];
        assert_eq!((c(&s.title), c(&s.link), c(&s.image)), ("첫 글 굵게", "https://example.com/a?x=1&y=2", "https://example.com/a.webp"));
        assert_eq!(s.when, 1798353522);
        assert_eq!(g.text(0), "짧은 요약입니다.\n\n첫 문단 & 끝\n\n둘째\n줄 가");
        assert_eq!(c(&g.stories[1].title), "Tom & Jerry");
        assert_eq!((g.text(1), c(&g.stories[1].image), c(&g.stories[1].link)), ("Hello there", "https://example.org/i.jpg", ""));
        assert_eq!(g.stories[1].when, 1798353480);
    }

    #[test]
    fn atom_too() {
        let g = got(br#"<feed xmlns="http://www.w3.org/2005/Atom"><title>A</title><link href="https://example.com/"/><entry><title type="html">One</title>
<link rel="edit" href="https://example.com/edit"/><link rel="alternate" href='https://example.com/one'/><updated>2026-12-27T15:38:42.123+09:00</updated><summary>S</summary><content type="html">S and more</content></entry></feed>"#, 9000).unwrap();
        assert_eq!((c(&g.stories[0].link), g.stories[0].when, g.text(0)), ("https://example.com/one", 1798353522, "S and more"));
    }

    #[test]
    fn a_page_is_no_feed_but_may_name_one() {
        let page = br#"<!doctype html><html><head><link rel="icon" href="/i.png"><link rel="alternate" type="application/rss+xml" title="x" href="/rss/"></head></html>"#;
        assert!(got(page, 100).is_none());
        assert_eq!(named(page), Some(&b"/rss/"[..]));
        assert_eq!(named(b"<html><link rel=a>"), None);
    }

    #[test]
    fn cut_or_damaged_anywhere_it_stays_whole() {
        let all = RSS.as_bytes();
        for n in 0..all.len() {
            if let Some(g) = got(&all[..n], 700) {
                for i in 0..g.stories.len() {
                    g.text(i);
                    c(&g.stories[i].title);
                }
            }
            let mut bad = all.to_vec();
            for at in [n, (n * 7 + 3) % all.len()] {
                bad[at] = [b'<', 0xff, b'&', 0, b'>', b'"'][n % 6];
            }
            if let Some(g) = got(&bad, 300) {
                (0..g.stories.len()).for_each(|i| { g.text(i); });
            }
        }
    }

    #[test]
    fn a_text_that_is_too_long_ends_between_letters() {
        let long = format!("<rss><item><title>{}</title><description>{}</description></item></rss>", "가".repeat(300), "나".repeat(9000));
        let g = got(long.as_bytes(), 1000).unwrap();
        assert_eq!(c(&g.stories[0].title).chars().count(), 53);
        assert!(g.text(0).chars().all(|c| c == '나'));
    }

    /// With a real one: FEED=<file> cargo test a_real_one -- --nocapture
    #[test]
    fn a_real_one() {
        let Ok(path) = std::env::var("FEED") else { return };
        let g = got(&std::fs::read(path).unwrap(), 60000).unwrap();
        println!("{} {}", c(&g.name), g.stories.len());
        for (i, s) in g.stories.iter().enumerate() {
            println!("{} | {} | {} | {}", c(&s.title), s.when, c(&s.image), g.text(i).len());
        }
        println!("{}", g.text(0));
    }
}
