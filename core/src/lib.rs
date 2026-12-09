use std::{ffi::c_void, panic::catch_unwind};

const STAGES: &[&str] = &[
    "Merger",
    "ExtractAudio",
    "EmbedThumbnail",
    "Metadata",
    "EmbedSubtitle",
    "FixupM3u8",
    "FixupM4a",
    "FixupDuplicateMoov",
    "FixupTimestamp",
    "FixupStretched",
    "VideoConvertor",
    "VideoRemuxer",
    "ThumbnailsConvertor",
    "MoveFiles",
    "SponsorBlock",
    "ModifyChapters",
];

#[repr(i32)]
#[derive(Clone, Copy, Debug, PartialEq)]
enum Kind {
    Progress,
    Title,
    File,
    Streams,
    Destination,
    Playlist,
    Stage,
    Log,
}

#[repr(C)]
pub struct Event {
    kind: Kind,
    text: *const u8,
    length: usize,
    downloaded: f64,
    total: f64,
    speed: f64,
    eta: f64,
    index: i32,
    count: i32,
    error: u8,
}

impl Event {
    fn new(kind: Kind, text: &str) -> Self {
        Self {
            kind,
            text: text.as_ptr(),
            length: text.len(),
            downloaded: f64::NAN,
            total: f64::NAN,
            speed: f64::NAN,
            eta: f64::NAN,
            index: 0,
            count: 0,
            error: 0,
        }
    }
}

fn parse(line: &str, stderr: bool, mut emit: impl FnMut(&Event)) {
    if let Some(rest) = line.strip_prefix("@@P ") {
        let mut fields = rest.split('|');
        let mut number = || {
            fields
                .next()
                .and_then(|s| s.trim().parse::<f64>().ok())
                .filter(|n| n.is_finite())
                .unwrap_or(f64::NAN)
        };
        let mut event = Event::new(Kind::Progress, "");
        event.downloaded = number();
        let exact = number();
        let estimated = number();
        event.total = if exact.is_nan() { estimated } else { exact };
        event.speed = number();
        event.eta = number();
        emit(&event);
        return;
    }
    if let Some(rest) = line.strip_prefix("@@T ") {
        emit(&Event::new(Kind::Title, rest));
        return;
    }
    if let Some(rest) = line.strip_prefix("@@F ") {
        emit(&Event::new(Kind::File, rest));
        emit(&Event::new(Kind::Log, &format!("Saved: {rest}")));
        return;
    }
    if let Some(rest) = line.strip_prefix("[download] ") {
        if rest.starts_with("Destination:") {
            emit(&Event::new(Kind::Destination, ""));
        } else if let Some(rest) = rest.strip_prefix("Downloading item ")
            && let Some((index, count)) = rest.split_once(" of ")
            && let (Ok(index), Ok(count)) = (index.trim().parse(), count.trim().parse())
        {
            let mut event = Event::new(Kind::Playlist, "");
            event.index = index;
            event.count = count;
            emit(&event);
        }
    } else if line.starts_with("[info] ") {
        if let Some((_, formats)) = line.split_once("format(s): ") {
            let mut event = Event::new(Kind::Streams, "");
            event.count = i32::try_from(formats.trim().split('+').count()).unwrap_or(i32::MAX);
            emit(&event);
        }
    } else if let Some(rest) = line.strip_prefix('[')
        && let Some((stage, _)) = rest.split_once(']')
        && STAGES.contains(&stage)
    {
        emit(&Event::new(Kind::Stage, stage));
    }
    let mut event = Event::new(Kind::Log, line);
    event.error = u8::from(stderr && line.starts_with("ERROR"));
    emit(&event);
}

/// # Safety
/// The input points to size readable bytes. The callback must not unwind or retain event pointers.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn uvd_parse_event(
    text: *const u8,
    size: usize,
    stderr: u8,
    callback: Option<extern "C" fn(*mut c_void, *const Event)>,
    context: *mut c_void,
) -> i32 {
    catch_unwind(|| {
        let Some(callback) = callback else { return -1 };
        if text.is_null() || size > 4 * 1024 * 1024 || stderr > 1 {
            return -1;
        }
        let Ok(text) = std::str::from_utf8(unsafe { std::slice::from_raw_parts(text, size) })
        else {
            return -1;
        };
        parse(text, stderr != 0, |event| callback(context, event));
        0
    })
    .unwrap_or(-2)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn estimated_progress_and_finite_values() {
        parse("@@P 1024|NA|4096|NaN|inf", false, |p| {
            assert_eq!(p.kind, Kind::Progress);
            assert_eq!(p.downloaded, 1024.0);
            assert_eq!(p.total, 4096.0);
            assert!(p.speed.is_nan() && p.eta.is_nan());
        });
    }
    #[test]
    fn unicode_and_embedded_nul() {
        let title = "视频 🎬\0";
        parse(&format!("@@T {title}"), false, |event| {
            assert_eq!(event.kind, Kind::Title);
            assert_eq!(
                unsafe { std::slice::from_raw_parts(event.text, event.length) },
                title.as_bytes()
            );
        });
    }

    #[test]
    fn rejects_invalid_utf8() {
        extern "C" fn unused(_: *mut c_void, _: *const Event) {
            unreachable!()
        }
        assert_eq!(
            unsafe { uvd_parse_event([0xff].as_ptr(), 1, 0, Some(unused), std::ptr::null_mut()) },
            -1
        );
    }
}
