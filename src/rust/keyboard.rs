// SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// Candidate model derived from the KDE keyboard, Kristen McWilliam, 2026.
// Qt model notifications stay in the bridge; Rust owns candidate data.
use crate::Text;
#[derive(Default)]
pub struct Candidates {
    rows: Vec<Vec<u16>>,
    query: Vec<u16>,
    trigger: Vec<u16>,
}
#[no_mangle]
pub extern "C" fn fllm_candidates_new() -> *mut Candidates {
    Box::into_raw(Box::default())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_candidates_free(p: *mut Candidates) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_candidates_replace(
    p: &mut Candidates,
    rows: *const Text,
    len: usize,
) {
    // Construct first so callers can safely provide views into the old model.
    let next = if len == 0 {
        Vec::new()
    } else {
        std::slice::from_raw_parts(rows, len)
            .iter()
            .map(|s| s.copy())
            .collect()
    };
    p.rows = next;
}
#[no_mangle]
pub extern "C" fn fllm_candidates_len(p: &Candidates) -> usize {
    p.rows.len()
}
#[no_mangle]
pub extern "C" fn fllm_candidates_at(p: &Candidates, row: usize) -> Text {
    Text::view(p.rows.get(row).map_or(&[], Vec::as_slice))
}
#[no_mangle]
pub extern "C" fn fllm_candidates_property(p: &Candidates, query: bool) -> Text {
    Text::view(if query { &p.query } else { &p.trigger })
}
#[no_mangle]
pub unsafe extern "C" fn fllm_candidates_set_property(
    p: &mut Candidates,
    query: bool,
    text: Text,
) -> bool {
    let next = text.copy();
    let target = if query { &mut p.query } else { &mut p.trigger };
    if *target == next {
        return false;
    }
    *target = next;
    true
}
pub struct Hold {
    armed: bool,
    threshold: i32,
}
#[no_mangle]
pub extern "C" fn fllm_hold_new() -> *mut Hold {
    Box::into_raw(Box::new(Hold {
        armed: false,
        threshold: 500,
    }))
}
#[repr(C)]
pub struct HoldInput {
    event: u32,
    key: i32,
    has_key: bool,
    has_text: bool,
    modifier_allowed: bool,
    candidates: bool,
}
#[repr(C)]
pub struct HoldResult {
    action: u32,
    consume: bool,
    duration: i32,
}
#[no_mangle]
pub extern "C" fn fllm_hold_threshold(hold: &mut Hold, value: i32) {
    hold.threshold = value;
}
#[no_mangle]
pub extern "C" fn fllm_hold_event(hold: &mut Hold, input: &HoldInput) -> HoldResult {
    // Qt key ABI values are checked by the adapter. Modifier permission is the
    // unchanged original Rust Alt-hold policy, including normal-repeat refusal.
    let allowed = input.has_key
        && input.has_text
        && input.modifier_allowed
        && input.candidates
        && !matches!(input.key, 0x01000003 | 0x01000007);
    let transition = match input.event {
        0 => fllm_hold_transition(hold, 0, allowed, false),
        4 => fllm_hold_transition(hold, 1, false, input.candidates),
        _ => 0,
    };
    HoldResult {
        action: match transition {
            1 => 5,
            2 => 1,
            _ => 0,
        },
        consume: transition == 1,
        duration: if transition == 1 { hold.threshold } else { 0 },
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_hold_free(p: *mut Hold) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_hold_transition(
    hold: &mut Hold,
    event: u32,
    allowed: bool,
    candidates: bool,
) -> u32 {
    let armed = &mut hold.armed;
    match event {
        0 if allowed => {
            *armed = true;
            1
        }
        1 => {
            let open = *armed && candidates;
            *armed = false;
            if open {
                2
            } else {
                0
            }
        }
        2 => {
            *armed = false;
            0
        }
        _ => 0,
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn candidate_ownership_and_unicode_round_trip() {
        unsafe {
            let mut c = Candidates::default();
            let mut original = vec![0xd83d, 0xdc0b, 0x05d0];
            let t = Text::view(&original);
            fllm_candidates_replace(&mut c, &t, 1);
            original.fill(0);
            assert_eq!(c.rows[0], [0xd83d, 0xdc0b, 0x05d0]);
            assert_eq!(fllm_candidates_at(&c, usize::MAX).len, 0);
            fllm_candidates_replace(&mut c, std::ptr::null(), 0);
            assert!(c.rows.is_empty());
        }
    }
    #[test]
    fn reset_does_not_erase_query_or_trigger() {
        unsafe {
            let mut c = Candidates::default();
            let t = [97];
            assert!(fllm_candidates_set_property(&mut c, true, Text::view(&t)));
            assert!(!fllm_candidates_set_property(&mut c, true, Text::view(&t)));
            fllm_candidates_replace(&mut c, std::ptr::null(), 0);
            assert_eq!(c.query, t);
        }
    }
    #[test]
    fn hold_cancel_expiry_and_repeat() {
        let mut armed = Hold {
            armed: false,
            threshold: 500,
        };
        assert_eq!(fllm_hold_transition(&mut armed, 1, false, true), 0);
        assert_eq!(fllm_hold_transition(&mut armed, 0, true, false), 1);
        assert_eq!(fllm_hold_transition(&mut armed, 1, false, true), 2);
        assert_eq!(fllm_hold_transition(&mut armed, 1, false, true), 0);
        fllm_hold_transition(&mut armed, 0, true, false);
        fllm_hold_transition(&mut armed, 2, false, false);
        assert!(!armed.armed);
    }
    #[test]
    fn repeated_model_replacement_has_no_history() {
        unsafe {
            let mut c = Candidates::default();
            for i in 0..100_000 {
                let t = [i as u16];
                let v = Text::view(&t);
                fllm_candidates_replace(&mut c, &v, 1);
                assert_eq!(c.rows.len(), 1);
            }
        }
    }
    #[test]
    fn hold_event_keeps_plain_repeat_modifiers_delete_and_timer_policy() {
        let mut hold = Hold {
            armed: false,
            threshold: 500,
        };
        for has_key in [false, true] {
            for has_text in [false, true] {
                for modifier_allowed in [false, true] {
                    for candidates in [false, true] {
                        for key in [65, 0x01000003, 0x01000007] {
                            fllm_hold_transition(&mut hold, 2, false, false);
                            let input = HoldInput {
                                event: 0,
                                key,
                                has_key,
                                has_text,
                                modifier_allowed,
                                candidates,
                            };
                            let result = fllm_hold_event(&mut hold, &input);
                            let allowed =
                                has_key && has_text && modifier_allowed && candidates && key == 65;
                            assert_eq!(result.action, if allowed { 5 } else { 0 });
                            assert_eq!(result.consume, allowed);
                            assert_eq!(result.duration, if allowed { 500 } else { 0 });
                            let expiry = HoldInput { event: 4, ..input };
                            assert_eq!(
                                fllm_hold_event(&mut hold, &expiry).action,
                                if allowed { 1 } else { 0 }
                            );
                            assert_eq!(fllm_hold_event(&mut hold, &expiry).action, 0);
                        }
                    }
                }
            }
        }
        fllm_hold_threshold(&mut hold, 750);
        let input = HoldInput {
            event: 0,
            key: 65,
            has_key: true,
            has_text: true,
            modifier_allowed: true,
            candidates: true,
        };
        assert_eq!(fllm_hold_event(&mut hold, &input).duration, 750);
    }
}
