// SPDX-FileCopyrightText: 2024 Aleix Pol i Gonzalez <aleixpol@kde.org>
// SPDX-FileCopyrightText: 2025 Devin Lin <devin@kde.org>
// SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
//! Input policy uses protocol integers and checked ranges. Qt remains the
//! Unicode/keysym codec, preserving its treatment of split UTF-8/UTF-16 units.
#[repr(C)]
#[derive(Debug, PartialEq, Eq)]
pub struct Range {
    pub start: usize,
    pub end: usize,
}
#[no_mangle]
pub extern "C" fn fllm_input_hints(hint: u32, purpose: u32, auto_capitalization: bool) -> u32 {
    let mut flags = 1; // Predictive text remains disabled, as in the original.
    if hint & 0xc0 != 0 {
        flags |= 1 << 1;
    }
    if hint & 4 == 0 || !auto_capitalization {
        flags |= 1 << 2;
    }
    for (source, target) in [(8, 3), (16, 4), (256, 5), (512, 6)] {
        if hint & source != 0 {
            flags |= 1 << target;
        }
    }
    flags |= match purpose {
        2 => 1 << 7,
        3 => 1 << 8,
        4 => 1 << 9,
        5 => 1 << 10,
        6 => 1 << 11,
        8 => 1 << 1,
        9 => 1 << 12,
        10 => 1 << 13,
        11 => (1 << 12) | (1 << 13),
        12 => 1 << 5,
        _ => 0,
    };
    flags
}
#[no_mangle]
pub extern "C" fn fllm_input_navigation(
    arrow: bool,
    enter: bool,
    enabled: bool,
    active: bool,
    exposed: bool,
) -> bool {
    exposed && enabled && (arrow || (active && enter))
}
#[no_mangle]
pub extern "C" fn fllm_input_key_forward(
    ignored: bool,
    empty_text: bool,
    enter: bool,
    release: bool,
) -> u32 {
    if ignored {
        0
    } else if empty_text || enter {
        1
    } else if release {
        2
    } else {
        0
    }
}
#[no_mangle]
pub extern "C" fn fllm_input_byte_range(
    length: usize,
    cursor: u32,
    anchor: u32,
    kind: u32,
) -> Range {
    let cursor = (cursor as usize).min(length);
    let anchor = (anchor as usize).min(length);
    match kind {
        0 => Range {
            start: cursor.min(anchor),
            end: cursor.max(anchor),
        },
        1 => Range {
            start: 0,
            end: cursor,
        },
        2 => Range {
            start: cursor,
            end: length,
        },
        3 => Range {
            start: 0,
            end: anchor,
        },
        _ => Range { start: 0, end: 0 },
    }
}
#[no_mangle]
pub extern "C" fn fllm_input_character_range(
    length: usize,
    cursor: usize,
    start: i32,
    count: i32,
    style: bool,
) -> Range {
    let length = i64::try_from(length).unwrap_or(i64::MAX);
    let cursor = i64::try_from(cursor).unwrap_or(i64::MAX).clamp(0, length);
    if style {
        Range {
            start: (i64::from(start).clamp(0, length)) as usize,
            end: (i64::from(start) + i64::from(count)).clamp(0, length) as usize,
        }
    } else {
        let start = cursor.saturating_add(i64::from(start)).clamp(0, length);
        let end = start.saturating_add(i64::from(count)).clamp(start, length);
        Range {
            start: start as usize,
            end: end as usize,
        }
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn password_and_prediction_restrictions_survive_all_purposes() {
        for purpose in 0..20 {
            assert_eq!(fllm_input_hints(0xc0, purpose, true) & 3, 3);
            assert_eq!(fllm_input_hints(0, purpose, true) & 5, 5);
        }
        assert_eq!(fllm_input_hints(4, 8, true) & 3, 3);
    }
    #[test]
    fn malformed_offsets_cannot_overflow_or_wrap_deletion() {
        assert_eq!(
            fllm_input_byte_range(20, u32::MAX, 2, 0),
            Range { start: 2, end: 20 }
        );
        assert_eq!(
            fllm_input_character_range(20, 10, i32::MAX, i32::MAX, false),
            Range { start: 20, end: 20 }
        );
        assert_eq!(
            fllm_input_character_range(20, 10, i32::MIN, i32::MIN, false),
            Range { start: 0, end: 0 }
        );
        assert_eq!(
            fllm_input_character_range(20, 10, 4, -8, true),
            Range { start: 4, end: 0 }
        );
    }
    #[test]
    fn navigation_and_text_events_preserve_original_forwarding() {
        assert!(fllm_input_navigation(true, false, true, false, true));
        assert!(!fllm_input_navigation(false, true, true, false, true));
        assert!(!fllm_input_navigation(true, false, true, true, false));
        assert_eq!(fllm_input_key_forward(false, false, false, false), 0);
        assert_eq!(fllm_input_key_forward(false, false, false, true), 2);
        assert_eq!(fllm_input_key_forward(false, false, true, false), 1);
        assert_eq!(fllm_input_key_forward(true, true, true, true), 0);
    }
}
