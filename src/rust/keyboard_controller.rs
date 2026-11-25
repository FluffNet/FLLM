// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Greeter-side keyboard selection state. Qt transports/configuration remain
//! adapters; delayed callbacks cannot make a retired user selection ready.
use crate::Text;
#[derive(Default)]
pub struct Controller {
    text: [Vec<u16>; 4], // selected user, error, date locale, login display
    serial: u32,
    pending_serial: u32,
    applying_serial: u32,
    preparing_serial: u32,
    preparing: bool,
    active: u32,
    last: u32,
    count: u32,
    connected: bool,
    ready: bool,
    pending: bool,
    applying: bool,
    confirming: bool,
    fallback: bool,
    locale: bool,
    panel: bool,
    retired: bool,
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_controller_new() -> *mut Controller {
    Box::into_raw(Box::default())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_keyboard_controller_free(p: *mut Controller) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_controller_value(p: &Controller, field: u32) -> u32 {
    match field {
        0 => p.serial,
        1 => p.pending_serial,
        2 => p.applying_serial,
        3 => p.active,
        4 => p.last,
        5 => p.count,
        6 => p.connected.into(),
        7 => p.ready.into(),
        8 => p.pending.into(),
        9 => p.applying.into(),
        10 => p.confirming.into(),
        11 => p.fallback.into(),
        12 => p.locale.into(),
        13 => p.panel.into(),
        _ => 0,
    }
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_controller_text(p: &Controller, field: u32) -> Text {
    Text::view(p.text.get(field as usize).map_or(&[], Vec::as_slice))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_keyboard_controller_set_text(
    p: &mut Controller,
    field: u32,
    value: Text,
) -> bool {
    if field == 2 {
        p.locale = true;
    }
    let Some(text) = p.text.get_mut(field as usize) else {
        return false;
    };
    let new = value.copy();
    if *text == new {
        return false;
    }
    *text = new;
    true
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_controller_connected(p: &mut Controller, connected: bool) {
    p.connected = connected;
}
fn advance(p: &mut Controller) -> bool {
    if p.retired {
        return false;
    }
    let Some(next) = p.serial.checked_add(1) else {
        p.retired = true;
        p.ready = false;
        p.pending = false;
        p.applying = false;
        p.preparing = false;
        p.confirming = false;
        return false;
    };
    p.serial = next;
    true
}
#[no_mangle]
pub unsafe extern "C" fn fllm_keyboard_controller_select(p: &mut Controller, user: Text) -> bool {
    p.text[0] = user.copy();
    p.fallback = false;
    p.locale = false;
    p.text[2].clear();
    p.ready = false;
    p.text[1].clear();
    p.pending = false;
    advance(p)
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_controller_accept(p: &Controller, serial: u32) -> bool {
    !p.retired && serial == p.serial
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_controller_queue(p: &mut Controller, serial: u32) -> bool {
    if !fllm_keyboard_controller_accept(p, serial) {
        return false;
    }
    p.locale = true;
    p.pending_serial = serial;
    p.pending = true;
    true
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_controller_begin(p: &mut Controller) -> bool {
    if p.retired || p.applying || p.preparing || !p.pending {
        return false;
    }
    p.pending = false;
    p.preparing = true;
    p.preparing_serial = p.pending_serial;
    true
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_controller_applied(p: &mut Controller, count: u32) {
    if !p.preparing || p.preparing_serial != p.serial || p.retired {
        return;
    }
    p.preparing = false;
    p.count = count;
    p.applying = true;
    p.confirming = false;
    p.applying_serial = p.preparing_serial;
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_controller_preparing(p: &Controller, serial: u32) -> bool {
    !p.retired && p.preparing && p.preparing_serial == serial && serial == p.serial
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_controller_cancel_preparation(p: &mut Controller, serial: u32) {
    if p.preparing && p.preparing_serial == serial {
        p.preparing = false;
    }
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_controller_shortcut(p: &Controller, target: i32) -> i32 {
    if !p.ready || p.retired || p.count == 0 {
        return -1;
    }
    let selected = match target {
        -1 => (p.active + 1) % p.count,
        -2 => p.last,
        n if n >= 0 => n as u32,
        _ => return -1,
    };
    if selected < p.count {
        i32::try_from(selected).unwrap_or(-1)
    } else {
        -1
    }
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_controller_confirm(p: &mut Controller) -> bool {
    if p.retired || !p.applying || p.confirming {
        return false;
    }
    p.confirming = true;
    true
}
// 0 stale; 1 completed old selection; 2 failed; 3 current selection ready.
#[no_mangle]
pub extern "C" fn fllm_keyboard_controller_complete(
    p: &mut Controller,
    serial: u32,
    ok: bool,
) -> u32 {
    if p.retired || !p.applying || serial != p.applying_serial {
        return 0;
    }
    p.applying = false;
    p.confirming = false;
    if !ok {
        return 2;
    }
    p.active = 0;
    p.last = 0;
    if serial == p.serial {
        p.text[1].clear();
        p.ready = true;
        3
    } else {
        1
    }
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_controller_layout(p: &mut Controller, index: u32) -> bool {
    if index >= p.count {
        return false;
    }
    if p.active != index {
        p.last = p.active;
    }
    p.active = index;
    true
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_controller_can_switch(p: &Controller, index: i32) -> bool {
    p.ready && index >= 0 && (index as u32) < p.count && !p.retired
}
#[no_mangle]
pub unsafe extern "C" fn fllm_keyboard_controller_fail(p: &mut Controller, reason: Text) -> bool {
    let unresolved = !p.locale;
    p.locale = true;
    p.ready = false;
    p.applying = false;
    p.preparing = false;
    p.confirming = false;
    p.text[1] = reason.copy();
    unresolved
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_controller_fallback(p: &mut Controller) -> bool {
    if p.pending || p.fallback || !advance(p) {
        return false;
    }
    p.fallback = true;
    p.pending_serial = p.serial;
    p.pending = true;
    true
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_controller_panel(p: &mut Controller, visible: bool) -> bool {
    if p.panel == visible {
        return false;
    }
    p.panel = visible;
    true
}
#[cfg(test)]
mod tests {
    use super::*;
    fn select(p: &mut Controller) {
        unsafe {
            assert!(fllm_keyboard_controller_select(p, Text::view(&[97])));
        }
    }
    fn stage(p: &mut Controller) {
        assert!(fllm_keyboard_controller_queue(p, p.serial));
        assert!(fllm_keyboard_controller_begin(p));
        fllm_keyboard_controller_applied(p, 2);
        assert!(fllm_keyboard_controller_confirm(p));
    }
    #[test]
    fn user_replacement_waits_for_original_apply_without_publishing_it() {
        let mut p = Controller::default();
        select(&mut p);
        stage(&mut p);
        let old = p.serial;
        select(&mut p);
        assert!(fllm_keyboard_controller_queue(&mut p, old + 1));
        assert!(!fllm_keyboard_controller_begin(&mut p));
        assert_eq!(fllm_keyboard_controller_complete(&mut p, old, true), 1);
        assert!(!p.ready);
        assert!(fllm_keyboard_controller_begin(&mut p));
        fllm_keyboard_controller_applied(&mut p, 3);
        assert_eq!(fllm_keyboard_controller_complete(&mut p, old, true), 0);
        assert_eq!(fllm_keyboard_controller_complete(&mut p, old + 1, true), 3);
        assert!(p.ready);
    }
    #[test]
    fn failed_selection_falls_back_once_and_rejects_its_delayed_reply() {
        let mut p = Controller::default();
        select(&mut p);
        stage(&mut p);
        let old = p.serial;
        unsafe {
            fllm_keyboard_controller_fail(&mut p, Text::view(&[120]));
        }
        assert!(fllm_keyboard_controller_fallback(&mut p));
        assert!(!fllm_keyboard_controller_accept(&p, old));
        assert_eq!(fllm_keyboard_controller_complete(&mut p, old, true), 0);
        assert!(fllm_keyboard_controller_begin(&mut p));
        fllm_keyboard_controller_applied(&mut p, 1);
        unsafe {
            fllm_keyboard_controller_fail(&mut p, Text::view(&[120]));
        }
        assert!(!fllm_keyboard_controller_fallback(&mut p));
        assert!(!p.ready);
    }
    #[test]
    fn layout_history_panel_and_exhausted_generations_are_bounded() {
        let mut p = Controller::default();
        select(&mut p);
        stage(&mut p);
        let serial = p.serial;
        assert_eq!(fllm_keyboard_controller_complete(&mut p, serial, true), 3);
        assert!(fllm_keyboard_controller_layout(&mut p, 1));
        assert_eq!(p.last, 0);
        assert!(!fllm_keyboard_controller_layout(&mut p, 2));
        assert_eq!(p.active, 1);
        assert!(fllm_keyboard_controller_panel(&mut p, true));
        assert!(!fllm_keyboard_controller_panel(&mut p, true));
        p.serial = u32::MAX;
        unsafe {
            assert!(!fllm_keyboard_controller_select(&mut p, Text::view(&[])));
        }
        assert!(!p.ready);
        assert!(!fllm_keyboard_controller_accept(&p, u32::MAX));
        assert!(!fllm_keyboard_controller_fallback(&mut p));
    }
}

#[cfg(test)]
mod preparation_tests {
    use super::*;
    #[test]
    fn replacement_during_preparation_cannot_publish_old_configuration() {
        let mut p = Controller::default();
        unsafe {
            fllm_keyboard_controller_select(&mut p, Text::view(&[97]));
        }
        let old = p.serial;
        assert!(fllm_keyboard_controller_queue(&mut p, old));
        assert!(fllm_keyboard_controller_begin(&mut p));
        assert!(fllm_keyboard_controller_preparing(&p, old));
        unsafe {
            fllm_keyboard_controller_select(&mut p, Text::view(&[98]));
        }
        let new = p.serial;
        assert!(fllm_keyboard_controller_queue(&mut p, new));
        assert!(!fllm_keyboard_controller_preparing(&p, old));
        assert!(!fllm_keyboard_controller_begin(&mut p));
        fllm_keyboard_controller_applied(&mut p, 3);
        assert!(!p.applying);
        fllm_keyboard_controller_cancel_preparation(&mut p, old);
        assert!(fllm_keyboard_controller_begin(&mut p));
        fllm_keyboard_controller_applied(&mut p, 3);
        assert_eq!(fllm_keyboard_controller_complete(&mut p, old, true), 0);
        assert_eq!(fllm_keyboard_controller_complete(&mut p, new, true), 3);
        assert_eq!(fllm_keyboard_controller_shortcut(&p, -1), 1);
        assert_eq!(fllm_keyboard_controller_shortcut(&p, -2), 0);
        assert_eq!(fllm_keyboard_controller_shortcut(&p, 3), -1);
    }
}
