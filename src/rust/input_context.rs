// SPDX-FileCopyrightText: 2021 Aleix Pol Gonzalez <aleixpol@kde.org>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
//! State belongs to one original input-method context. Qt owns only the
//! generated Wayland proxy and emits its signals after synchronous updates.
use crate::Text;
#[derive(Default)]
pub struct Context {
    retired: bool,
    text: Vec<u16>,
    cursor: u32,
    anchor: u32,
    serial: u32,
    key_serial: u32,
    key_time: u32,
    hint: u32,
    purpose: u32,
}
impl Context {
    fn erase(&mut self) {
        for unit in &mut self.text {
            unsafe {
                std::ptr::write_volatile(unit, 0);
            }
        }
        std::sync::atomic::compiler_fence(std::sync::atomic::Ordering::SeqCst);
    }
}
#[derive(Default)]
pub struct Plugin {
    grabbing: bool,
}
#[no_mangle]
pub extern "C" fn fllm_input_plugin_new() -> *mut Plugin {
    Box::into_raw(Box::default())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_input_plugin_free(p: *mut Plugin) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_input_plugin_grabbing(p: &Plugin) -> bool {
    p.grabbing
}
#[no_mangle]
pub extern "C" fn fllm_input_plugin_set_grabbing(p: &mut Plugin, grabbing: bool) -> bool {
    if p.grabbing == grabbing {
        return false;
    }
    p.grabbing = grabbing;
    true
}
#[no_mangle]
pub extern "C" fn fllm_input_context_active(p: &Context) -> bool {
    !p.retired
}
#[no_mangle]
pub extern "C" fn fllm_input_context_retire(p: &mut Context) {
    p.erase();
    let mut next = Context::default();
    next.retired = true;
    *p = next;
}
impl Drop for Context {
    fn drop(&mut self) {
        self.erase();
    }
}
#[no_mangle]
pub extern "C" fn fllm_input_context_new() -> *mut Context {
    Box::into_raw(Box::default())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_input_context_free(p: *mut Context) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_input_context_content(p: &mut Context, hint: u32, purpose: u32) {
    if p.retired {
        return;
    }
    p.hint = hint;
    p.purpose = purpose;
}
#[no_mangle]
pub unsafe extern "C" fn fllm_input_context_surrounding(
    p: &mut Context,
    text: Text,
    cursor: u32,
    anchor: u32,
) {
    if p.retired {
        return;
    }
    let next = text.copy();
    p.erase();
    p.text = next;
    p.cursor = cursor;
    p.anchor = anchor;
}
#[no_mangle]
pub extern "C" fn fllm_input_context_serial(p: &mut Context, serial: u32) {
    if p.retired {
        return;
    }
    p.serial = serial;
}
#[no_mangle]
pub extern "C" fn fllm_input_context_key(p: &mut Context, serial: u32, time: u32) {
    if p.retired {
        return;
    }
    p.key_serial = serial;
    p.key_time = time;
}
#[no_mangle]
pub extern "C" fn fllm_input_context_text(p: &Context) -> Text {
    Text::view(&p.text)
}
#[no_mangle]
pub extern "C" fn fllm_input_context_value(p: &Context, field: u32) -> u32 {
    match field {
        0 => p.cursor,
        1 => p.anchor,
        2 => p.serial,
        3 => p.key_serial,
        4 => p.key_time,
        5 => p.hint,
        6 => p.purpose,
        _ => 0,
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn repeated_grab_and_retired_context_cannot_reacquire_or_revive() {
        let mut plugin = Plugin::default();
        assert!(fllm_input_plugin_set_grabbing(&mut plugin, true));
        for _ in 0..100_000 {
            assert!(!fllm_input_plugin_set_grabbing(&mut plugin, true));
        }
        assert!(fllm_input_plugin_set_grabbing(&mut plugin, false));
        assert!(fllm_input_plugin_set_grabbing(&mut plugin, true));
        let mut old = Context::default();
        unsafe {
            fllm_input_context_surrounding(&mut old, Text::view(&[65, 66]), 2, 1);
        }
        fllm_input_context_retire(&mut old);
        assert!(!fllm_input_context_active(&old));
        unsafe {
            fllm_input_context_surrounding(&mut old, Text::view(&[67]), 1, 0);
        }
        fllm_input_context_serial(&mut old, 99);
        fllm_input_context_key(&mut old, 10, 20);
        fllm_input_context_content(&mut old, 1, 2);
        assert!(old.text.is_empty());
        for field in 0..7 {
            assert_eq!(fllm_input_context_value(&old, field), 0);
        }
        assert!(fllm_input_context_active(&Context::default()));
    }
    #[test]
    fn contexts_do_not_share_text_positions_or_serials() {
        unsafe {
            let mut old = Context::default();
            let mut current = Context::default();
            let mut text: Vec<_> = "אב🙂cd".encode_utf16().collect();
            fllm_input_context_surrounding(&mut old, Text::view(&text), 6, 4);
            text.fill(0);
            assert_ne!(old.text, text);
            fllm_input_context_serial(&mut old, 17);
            fllm_input_context_key(&mut old, 18, 19);
            fllm_input_context_content(&mut old, 0xc0, 8);
            assert!(current.text.is_empty());
            assert_eq!(fllm_input_context_value(&current, 2), 0);
            for _ in 0..10000 {
                fllm_input_context_surrounding(&mut current, Text::view(&[97]), 1, 0);
            }
            assert_eq!(old.cursor, 6);
            assert_eq!(old.serial, 17);
            assert_eq!(old.key_serial, 18);
            old.erase();
            assert!(old.text.iter().all(|c| *c == 0));
            assert_eq!(current.text, [97]);
        }
    }
}
