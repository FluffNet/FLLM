// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
use crate::{
    compose::{self, Compose},
    layout_profile::{self, LayoutProfile},
    Text,
};
use std::ffi::{c_char, c_void, CString};
#[link(name = "xkbcommon")]
unsafe extern "C" {
    fn xkb_state_new(keymap: *mut c_void) -> *mut c_void;
    fn xkb_state_unref(state: *mut c_void);
    fn xkb_keymap_key_by_name(keymap: *mut c_void, name: *const c_char) -> u32;
    fn xkb_keymap_mod_get_index(keymap: *mut c_void, name: *const c_char) -> u32;
    fn xkb_keymap_num_layouts(keymap: *mut c_void) -> u32;
    fn xkb_state_update_mask(
        state: *mut c_void,
        depressed: u32,
        latched: u32,
        locked: u32,
        dep_group: u32,
        lat_group: u32,
        locked_group: u32,
    ) -> u32;
    fn xkb_state_key_get_utf8(state: *mut c_void, key: u32, buffer: *mut c_char, len: usize)
        -> i32;
    fn xkb_state_key_get_one_sym(state: *mut c_void, key: u32) -> u32;
}
pub(crate) struct State(pub(crate) *mut c_void);
impl Drop for State {
    fn drop(&mut self) {
        unsafe {
            xkb_state_unref(self.0);
        }
    }
}
// Field order is intentional: the state is dropped before its keymap.
pub struct GreeterKeys {
    state: Option<State>,
    profile: Option<LayoutProfile>,
    compose: Compose,
    text: Vec<u16>,
}
impl GreeterKeys {
    unsafe fn modifiers(&self, active: u32, shift: bool) -> bool {
        let (Some(state), Some(profile)) = (&self.state, &self.profile) else {
            return false;
        };
        if active >= xkb_keymap_num_layouts(profile.keymap.0) {
            return false;
        }
        let index = xkb_keymap_mod_get_index(profile.keymap.0, c"Shift".as_ptr());
        let mask = if shift {
            1u32.checked_shl(index).unwrap_or_default()
        } else {
            0
        };
        xkb_state_update_mask(state.0, mask, 0, 0, 0, 0, active);
        true
    }
    unsafe fn utf8(&mut self, code: u32) {
        let Some(state) = &self.state else {
            return;
        };
        let length = xkb_state_key_get_utf8(state.0, code, std::ptr::null_mut(), 0);
        if !(1..=1_048_576).contains(&length) {
            return;
        }
        let mut bytes = vec![0; length as usize + 1];
        if xkb_state_key_get_utf8(state.0, code, bytes.as_mut_ptr().cast(), bytes.len()) != length {
            return;
        }
        self.text = String::from_utf8_lossy(&bytes[..length as usize])
            .encode_utf16()
            .collect();
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_keys_new() -> *mut GreeterKeys {
    let compose = Compose::new(c"C.UTF-8".as_ptr(), 1 | 2);
    if !compose.available() {
        return std::ptr::null_mut();
    }
    Box::into_raw(Box::new(GreeterKeys {
        state: None,
        profile: None,
        compose,
        text: Vec::new(),
    }))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_keys_free(p: *mut GreeterKeys) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_keys_load(
    p: &mut GreeterKeys,
    layout: Text,
    variants: Text,
    model: Text,
    options: Text,
    active: u32,
) -> bool {
    let [Some(layout), Some(variants), Some(model), Some(options)] =
        [layout, variants, model, options].map(|s| String::from_utf16(&s.copy()).ok())
    else {
        return false;
    };
    let Some(profile) = layout_profile::compile(&layout, &variants, &model, &options) else {
        return false;
    };
    if active >= xkb_keymap_num_layouts(profile.keymap.0) {
        return false;
    }
    let state = xkb_state_new(profile.keymap.0);
    if state.is_null() {
        return false;
    }
    // Construct all replacement resources first. Drop the old state before its
    // keymap, and keep the old pair intact on every validation/allocation error.
    p.state = Some(State(state));
    p.profile = Some(profile);
    true
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_keys_active(p: &GreeterKeys, active: u32) -> bool {
    p.profile
        .as_ref()
        .is_some_and(|profile| active < xkb_keymap_num_layouts(profile.keymap.0))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_keys_code(p: &GreeterKeys, name: Text) -> i32 {
    let Some(profile) = &p.profile else {
        return 0;
    };
    let Ok(name) = CString::new(String::from_utf16_lossy(&name.copy())) else {
        return 0;
    };
    let code = xkb_keymap_key_by_name(profile.keymap.0, name.as_ptr());
    code.checked_add(0x02000000)
        .filter(|c| *c <= i32::MAX as u32)
        .map(|c| c as i32)
        .unwrap_or_default()
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_keys_label(
    p: &mut GreeterKeys,
    name: Text,
    active: u32,
    shift: bool,
) -> Text {
    p.text.clear();
    if !p.modifiers(active, shift) {
        return Text::view(&p.text);
    }
    let key = fllm_greeter_keys_code(p, name);
    if key == 0 {
        return Text::view(&p.text);
    }
    let code = (key - 0x02000000) as u32;
    p.utf8(code);
    if p.text.is_empty() {
        let symbol = xkb_state_key_get_one_sym(p.state.as_ref().unwrap().0, code);
        p.text = match symbol {
            0xfe51 => "´",
            0xfe50 => "`",
            0xfe52 => "^",
            0xfe57 => "¨",
            0xfe53 => "~",
            _ => "",
        }
        .encode_utf16()
        .collect();
    }
    Text::view(&p.text)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_keys_type(
    p: &mut GreeterKeys,
    key: i32,
    active: u32,
    shift: bool,
) -> Text {
    p.text.clear();
    if !(0x02000000..=0x020001ff).contains(&key) || !p.modifiers(active, shift) {
        return Text::view(&p.text);
    }
    let code = (key - 0x02000000) as u32;
    match compose::feed(
        &mut p.compose,
        xkb_state_key_get_one_sym(p.state.as_ref().unwrap().0, code),
    ) {
        1 | 3 => {}
        2 => {
            p.text = String::from_utf8_lossy(p.compose.result())
                .encode_utf16()
                .collect()
        }
        _ => p.utf8(code),
    }
    Text::view(&p.text)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_keys_cancel(p: &mut GreeterKeys) -> bool {
    let pending = p.compose.pending();
    compose::fllm_compose_reset(&mut p.compose);
    pending
}
#[cfg(test)]
mod tests {
    use super::*;
    fn text(s: &str) -> Vec<u16> {
        s.encode_utf16().collect()
    }
    #[test]
    fn replacement_preserves_old_map_on_failure_and_releases_on_success() {
        unsafe {
            let p = fllm_greeter_keys_new();
            let state = &mut *p;
            let us = text("us");
            let empty = [];
            assert!(fllm_greeter_keys_load(
                state,
                Text::view(&us),
                Text::view(&empty),
                Text::view(&empty),
                Text::view(&empty),
                0
            ));
            let name = text("AC01");
            let code = fllm_greeter_keys_code(state, Text::view(&name));
            assert_eq!(code, 0x02000026);
            assert_eq!(
                fllm_greeter_keys_type(state, code, 0, false).copy(),
                text("a")
            );
            assert!(!fllm_greeter_keys_load(
                state,
                Text::view(&us),
                Text::view(&empty),
                Text::view(&empty),
                Text::view(&empty),
                99
            ));
            assert_eq!(
                fllm_greeter_keys_type(state, code, 0, true).copy(),
                text("A")
            );
            for _ in 0..40 {
                assert!(fllm_greeter_keys_load(
                    state,
                    Text::view(&us),
                    Text::view(&empty),
                    Text::view(&empty),
                    Text::view(&empty),
                    0
                ));
            }
            fllm_greeter_keys_free(p);
        }
    }
    #[test]
    fn key_bounds_and_unknown_names() {
        unsafe {
            let p = fllm_greeter_keys_new();
            assert_eq!(fllm_greeter_keys_code(&*p, Text::view(&text("AC01"))), 0);
            assert!(fllm_greeter_keys_type(&mut *p, 0, 0, false)
                .copy()
                .is_empty());
            fllm_greeter_keys_free(p);
        }
    }
}
