// SPDX-FileCopyrightText: 2025 Oliver Beard <olib141@outlook.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
//! Session-picker inventory only. Desktop entry discovery/parsing uses KDE;
//! these rows cannot identify a running desktop or authorize session reuse.
use crate::Text;
use std::cmp::Ordering;
struct Session {
    kind: u32,
    path: Vec<u16>,
    name: Vec<u16>,
    comment: Vec<u16>,
}
#[derive(Default)]
pub struct Sessions {
    rows: Vec<Session>,
}
fn basename(path: &[u16]) -> &[u16] {
    path.rsplit(|c| *c == 47).next().unwrap_or(&[])
}
#[no_mangle]
pub extern "C" fn fllm_sessions_new() -> *mut Sessions {
    Box::into_raw(Box::default())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_sessions_free(p: *mut Sessions) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_sessions_offer(
    p: &mut Sessions,
    kind: u32,
    path: Text,
    name: Text,
    comment: Text,
) -> bool {
    if kind > 1 {
        return false;
    }
    let path = path.copy();
    if p.rows
        .iter()
        .any(|s| s.kind == kind && basename(&s.path) == basename(&path))
    {
        return false;
    }
    p.rows.push(Session {
        kind,
        path,
        name: name.copy(),
        comment: comment.copy(),
    });
    true
}
#[no_mangle]
pub unsafe extern "C" fn fllm_sessions_sort(
    p: &mut Sessions,
    compare: Option<extern "C" fn(Text, Text) -> i32>,
) {
    let Some(compare) = compare else { return };
    let plasma: Vec<u16> = "plasma".encode_utf16().collect();
    p.rows.sort_by(|a, b| {
        let aa = basename(&a.path).starts_with(&plasma);
        let bb = basename(&b.path).starts_with(&plasma);
        bb.cmp(&aa)
            .then_with(|| compare(Text::view(&a.name), Text::view(&b.name)).cmp(&0))
            .then_with(|| b.kind.cmp(&a.kind))
    });
}
#[no_mangle]
pub extern "C" fn fllm_sessions_count(p: &Sessions) -> usize {
    p.rows.len()
}
#[no_mangle]
pub extern "C" fn fllm_sessions_text(p: &Sessions, index: usize, field: u32) -> Text {
    Text::view(p.rows.get(index).map_or(&[], |s| match field {
        0 => &s.name,
        1 => &s.comment,
        2 => basename(&s.path),
        3 => &s.path,
        _ => &[],
    }))
}
#[no_mangle]
pub extern "C" fn fllm_sessions_value(p: &Sessions, index: usize, field: u32) -> u32 {
    let Some(row) = p.rows.get(index) else {
        return 0;
    };
    if field == 0 {
        return row.kind;
    }
    let mut different = false;
    let mut same = false;
    let mut ordinal = 1u32;
    for other in &p.rows {
        if other.path == row.path || other.name != row.name {
            continue;
        }
        if other.kind != row.kind {
            different = true
        } else {
            same = true;
            if other.path.cmp(&row.path) == Ordering::Less {
                ordinal = ordinal.saturating_add(1);
            }
        }
    }
    match field {
        1 => u32::from(different) | u32::from(same) * 2,
        2 => ordinal,
        _ => 0,
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    fn offer(p: &mut Sessions, kind: u32, path: &str, name: &str) -> bool {
        unsafe {
            fllm_sessions_offer(
                p,
                kind,
                Text::view(&path.encode_utf16().collect::<Vec<_>>()),
                Text::view(&name.encode_utf16().collect::<Vec<_>>()),
                Text::view(&[]),
            )
        }
    }
    extern "C" fn compare(a: Text, b: Text) -> i32 {
        unsafe {
            match a.copy().cmp(&b.copy()) {
                Ordering::Less => -1,
                Ordering::Equal => 0,
                Ordering::Greater => 1,
            }
        }
    }
    #[test]
    fn directory_precedence_and_plasma_wayland_order_are_preserved() {
        let mut p = Sessions::default();
        assert!(offer(&mut p, 0, "/local/plasma.desktop", "Plasma"));
        assert!(!offer(&mut p, 0, "/system/plasma.desktop", "Other"));
        assert!(offer(&mut p, 1, "/system/plasma.desktop", "Plasma"));
        offer(&mut p, 1, "/system/aaa.desktop", "AAA");
        unsafe {
            fllm_sessions_sort(&mut p, Some(compare));
        }
        assert_eq!(p.rows[0].kind, 1);
        assert_eq!(p.rows[1].kind, 0);
        assert_eq!(p.rows[2].name, vec![65, 65, 65]);
    }
    #[test]
    fn every_same_name_session_gets_a_distinct_stable_ordinal() {
        let mut p = Sessions::default();
        offer(&mut p, 1, "/b.desktop", "Desktop");
        offer(&mut p, 1, "/a.desktop", "Desktop");
        offer(&mut p, 1, "/c.desktop", "Desktop");
        offer(&mut p, 0, "/x.desktop", "Desktop");
        assert_eq!(fllm_sessions_value(&p, 0, 1), 3);
        assert_eq!(fllm_sessions_value(&p, 0, 2), 2);
        assert_eq!(fllm_sessions_value(&p, 1, 2), 1);
        assert_eq!(fllm_sessions_value(&p, 2, 2), 3);
        assert_eq!(fllm_sessions_value(&p, 3, 1), 1);
        assert_eq!(fllm_sessions_value(&p, 3, 2), 1);
    }
}
