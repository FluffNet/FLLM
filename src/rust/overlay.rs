// SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// Derived from KDE keyboard overlay behavior, Kristen McWilliam, 2026.
use crate::Text;
#[derive(Default)]
pub struct Overlay {
    text: Vec<u16>,
    trigger: Vec<u16>,
    scan: u32,
    ignore: u32,
    repeat: u32,
    visible: bool,
    swallow: bool,
    released: bool,
    echoes: u32,
    revision: u64,
}
impl Overlay {
    fn advance(&mut self) {
        self.revision = self.revision.checked_add(1).expect("overlay revision exhausted");
    }
}
#[no_mangle]
pub extern "C" fn fllm_overlay_revision(p: &Overlay) -> u64 { p.revision }
#[no_mangle]
pub extern "C" fn fllm_overlay_replacement_bytes(p: &Overlay) -> i32 {
    // input-method-v1 deletion indices/lengths are UTF-8 bytes, not Qt UTF-16 units.
    char::decode_utf16(p.text.iter().copied()).try_fold(0i32, |n, c| {
        n.checked_add(i32::try_from(c.ok()?.len_utf8()).ok()?)
    }).unwrap_or(-1)
}
#[no_mangle]
pub extern "C" fn fllm_overlay_new() -> *mut Overlay {
    Box::into_raw(Box::default())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_overlay_free(p: *mut Overlay) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_overlay_text(p: &Overlay, trigger: bool) -> Text {
    Text::view(if trigger { &p.trigger } else { &p.text })
}
#[no_mangle]
pub extern "C" fn fllm_overlay_scan(p: &Overlay) -> u32 {
    p.scan
}
#[no_mangle]
pub extern "C" fn fllm_overlay_visible(p: &Overlay) -> bool {
    p.visible
}
#[no_mangle]
pub extern "C" fn fllm_overlay_set_visible(p: &mut Overlay, v: bool) -> bool {
    let changed = p.visible != v;
    p.visible = v;
    changed
}
#[no_mangle]
pub extern "C" fn fllm_overlay_reset(p: &mut Overlay) -> u32 {
    p.advance();
    let changed = u32::from(p.visible)
        | (u32::from(!p.text.is_empty()) << 1)
        | (u32::from(!p.trigger.is_empty()) << 2);
    p.visible = false;
    p.text.clear();
    p.trigger.clear();
    p.scan = 0;
    p.repeat = 0;
    p.released = false;
    p.echoes = 0;
    changed
}
#[no_mangle]
pub unsafe extern "C" fn fllm_overlay_start(p: &mut Overlay, text: Text, scan: u32) -> bool {
    p.advance();
    let rollover = !p.text.is_empty();
    if rollover {
        p.ignore = p.scan;
        p.swallow = true;
    }
    p.text = text.copy();
    p.scan = scan;
    rollover
}
#[no_mangle]
pub unsafe extern "C" fn fllm_overlay_open(p: &mut Overlay, trigger: Text, text: Text) {
    p.advance();
    p.trigger = trigger.copy();
    p.text = text.copy();
}
#[no_mangle]
pub extern "C" fn fllm_overlay_discard(p: &mut Overlay, cancel: bool) {
    if (!cancel || !p.text.is_empty()) && !p.released {
        p.ignore = p.scan;
        p.swallow = true;
    }
}
// flags: stop grace=1, reset=2, consume=4, stop hold=8; zero dispatches.
#[no_mangle]
pub extern "C" fn fllm_overlay_release(
    p: &mut Overlay,
    scan: u32,
    auto_repeat: bool,
    grace: bool,
) -> u32 {
    let matches = scan == p.scan;
    let mut flags = u32::from(grace && matches);
    if p.repeat != 0 && scan == p.repeat {
        return flags | 2;
    }
    if p.swallow && scan == p.ignore {
        if !auto_repeat {
            p.swallow = false;
            p.ignore = 0;
        }
        return flags | 4;
    }
    if !p.text.is_empty() && matches {
        flags |= 8 | 4;
        if p.visible {
            p.released = true;
        } else {
            flags |= 2;
        }
    }
    flags
}
#[no_mangle]
pub extern "C" fn fllm_overlay_credit(p: &mut Overlay) {
    p.echoes = p.echoes.saturating_add(1);
}
#[no_mangle]
pub extern "C" fn fllm_overlay_external_change(
    p: &mut Overlay,
    settling: bool,
    holding: bool,
) -> bool {
    if p.echoes > 0 {
        p.echoes -= 1;
        false
    } else {
        !settling && (holding || p.visible)
    }
}
#[no_mangle]
pub extern "C" fn fllm_overlay_repeat(p: &mut Overlay) -> u32 {
    if p.released || p.text.is_empty() {
        0
    } else {
        p.repeat = p.scan;
        p.scan
    }
}
// 0 not visible, 1 cancel/continue, 2 cancel/consume, 3 navigation,
// 16..24 select candidate. Qt key values are stable bridge inputs.
#[no_mangle]
pub extern "C" fn fllm_overlay_key(p: &Overlay, key: i32, candidates: usize) -> u32 {
    if !p.visible {
        return 0;
    }
    if key == 0x01000000 {
        return 2;
    }
    if (49..=57).contains(&key) && ((key - 49) as usize) < candidates {
        return 16 + (key - 49) as u32;
    }
    if matches!(key, 0x01000012..=0x01000015 | 0x01000004) {
        3
    } else {
        1
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn replacement_is_utf8_bytes_and_rejects_broken_surrogates() {
        for (text, bytes) in [("", 0), ("a", 1), ("£", 2), ("€", 3), ("ש", 2), ("😺", 4), ("a\u{301}", 3)] {
            let p = Overlay { text: text.encode_utf16().collect(), ..Overlay::default() };
            assert_eq!(fllm_overlay_replacement_bytes(&p), bytes);
        }
        let p = Overlay { text: vec![0xd800], ..Overlay::default() };
        assert_eq!(fllm_overlay_replacement_bytes(&p), -1);
    }
    #[test]
    fn replacement_and_retirement_invalidate_original_notifications() {
        let mut p = Overlay::default();
        let initial = p.revision;
        unsafe { fllm_overlay_open(&mut p, Text::view(&[97]), Text::view(&[98])); }
        assert_ne!(p.revision, initial);
        let original = p.revision;
        fllm_overlay_reset(&mut p);
        assert_ne!(p.revision, original);
    }
    #[test]
    fn release_does_not_drop_visible_choices() {
        unsafe {
            let mut p = Overlay::default();
            fllm_overlay_start(&mut p, Text::view(&[97]), 38);
            p.visible = true;
            assert_eq!(fllm_overlay_release(&mut p, 38, false, false), 12);
            assert!(p.visible && p.released);
        }
    }
    #[test]
    fn rollover_swallows_only_original_physical_release() {
        unsafe {
            let mut p = Overlay::default();
            fllm_overlay_start(&mut p, Text::view(&[97]), 38);
            fllm_overlay_start(&mut p, Text::view(&[98]), 56);
            assert_eq!(fllm_overlay_release(&mut p, 38, false, false), 4);
            assert_eq!(p.scan, 56);
            assert_eq!(fllm_overlay_release(&mut p, 38, false, false), 0);
        }
    }
    #[test]
    fn echoes_expire_without_masking_external_motion() {
        let mut p = Overlay {
            visible: true,
            ..Overlay::default()
        };
        fllm_overlay_credit(&mut p);
        assert!(!fllm_overlay_external_change(&mut p, false, false));
        assert!(!fllm_overlay_external_change(&mut p, true, false));
        assert!(fllm_overlay_external_change(&mut p, false, false));
    }
    #[test]
    fn reset_preserves_required_release_suppression() {
        unsafe {
            let mut p = Overlay::default();
            fllm_overlay_start(&mut p, Text::view(&[97]), 38);
            p.visible = true;
            fllm_overlay_discard(&mut p, false);
            assert_eq!(fllm_overlay_reset(&mut p), 3);
            assert_eq!(fllm_overlay_release(&mut p, 38, true, false), 4);
            assert_eq!(fllm_overlay_release(&mut p, 38, false, false), 4);
            assert_eq!(fllm_overlay_release(&mut p, 38, false, false), 0);
        }
    }
    #[test]
    fn navigation_and_bounds() {
        let p = Overlay {
            visible: true,
            ..Overlay::default()
        };
        assert_eq!(fllm_overlay_key(&p, 49, 1), 16);
        assert_eq!(fllm_overlay_key(&p, 50, 1), 1);
        assert_eq!(fllm_overlay_key(&p, 0x1000012, 0), 3);
    }
}

#[no_mangle]
pub extern "C" fn fllm_overlay_suppress_repeat(p: &Overlay, scan: u32, repeat: bool) -> bool {
    repeat && (scan == p.scan || scan == p.repeat)
}
