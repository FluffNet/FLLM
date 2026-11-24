// SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
//! Own the system XKB compose objects in reverse-destruction order.
use std::ffi::{c_char, c_void};
#[link(name = "xkbcommon")]
unsafe extern "C" {
    fn xkb_context_new(flags: u32) -> *mut c_void;
    fn xkb_context_unref(p: *mut c_void);
    fn xkb_compose_table_new_from_locale(
        context: *mut c_void,
        locale: *const c_char,
        flags: u32,
    ) -> *mut c_void;
    fn xkb_compose_table_unref(p: *mut c_void);
    fn xkb_compose_state_new(table: *mut c_void, flags: u32) -> *mut c_void;
    fn xkb_compose_state_unref(p: *mut c_void);
    fn xkb_compose_state_feed(p: *mut c_void, key: u32) -> u32;
    fn xkb_compose_state_get_status(p: *mut c_void) -> u32;
    fn xkb_compose_state_get_utf8(p: *mut c_void, buf: *mut c_char, len: usize) -> i32;
    fn xkb_compose_state_reset(p: *mut c_void);
}
pub struct Compose {
    context: *mut c_void,
    table: *mut c_void,
    state: *mut c_void,
    text: Vec<u8>,
}
impl Drop for Compose {
    fn drop(&mut self) {
        unsafe {
            if !self.state.is_null() {
                xkb_compose_state_unref(self.state)
            }
            if !self.table.is_null() {
                xkb_compose_table_unref(self.table)
            }
            if !self.context.is_null() {
                xkb_context_unref(self.context)
            }
        }
    }
}
impl Compose {
    pub(crate) unsafe fn new(locale: *const c_char, flags: u32) -> Self {
        let mut c = Compose {
            context: xkb_context_new(flags),
            table: std::ptr::null_mut(),
            state: std::ptr::null_mut(),
            text: Vec::new(),
        };
        if !c.context.is_null() {
            c.table = xkb_compose_table_new_from_locale(
                c.context,
                if locale.is_null() {
                    c"C".as_ptr()
                } else {
                    locale
                },
                0,
            );
            if !c.table.is_null() {
                c.state = xkb_compose_state_new(c.table, 0);
            }
        }
        c
    }
    pub(crate) fn available(&self) -> bool {
        !self.context.is_null()
    }
    pub(crate) fn result(&self) -> &[u8] {
        &self.text
    }
    pub(crate) unsafe fn pending(&self) -> bool {
        !self.state.is_null() && xkb_compose_state_get_status(self.state) != 0
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_compose_new(locale: *const c_char) -> *mut Compose {
    Box::into_raw(Box::new(Compose::new(locale, 0)))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_compose_free(c: *mut Compose) {
    if !c.is_null() {
        drop(Box::from_raw(c));
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_compose_reset(c: &mut Compose) {
    c.text.clear();
    if !c.state.is_null() {
        xkb_compose_state_reset(c.state);
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_compose_feed(c: &mut Compose, key: u32) -> u32 {
    match feed(c, key) {
        3 => 0,
        status => status,
    }
}
pub(crate) unsafe fn feed(c: &mut Compose, key: u32) -> u32 {
    c.text.clear();
    if c.state.is_null() || key == 0 || xkb_compose_state_feed(c.state, key) != 1 {
        return 0;
    }
    match xkb_compose_state_get_status(c.state) {
        1 => 1,
        2 => {
            let n = xkb_compose_state_get_utf8(c.state, std::ptr::null_mut(), 0);
            if (1..=1_048_576).contains(&n) {
                c.text.resize(n as usize + 1, 0);
                let got =
                    xkb_compose_state_get_utf8(c.state, c.text.as_mut_ptr().cast(), c.text.len());
                if got == n {
                    c.text.truncate(n as usize);
                } else {
                    c.text.clear();
                }
            }
            xkb_compose_state_reset(c.state);
            2
        }
        3 => {
            xkb_compose_state_reset(c.state);
            3
        }
        _ => 0,
    }
}
#[no_mangle]
pub extern "C" fn fllm_compose_text(c: &Compose, len: &mut usize) -> *const u8 {
    *len = c.text.len();
    c.text.as_ptr()
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn compose_original_system_table_and_reset() {
        unsafe {
            let p = fllm_compose_new(c"en_US.UTF-8".as_ptr());
            let c = &mut *p;
            assert!(!c.state.is_null());
            assert_eq!(fllm_compose_feed(c, 0xff20), 1);
            assert_eq!(fllm_compose_feed(c, 0x61), 1);
            assert_eq!(fllm_compose_feed(c, 0x65), 2);
            assert_eq!(std::str::from_utf8(&c.text).unwrap(), "æ");
            fllm_compose_reset(c);
            assert!(c.text.is_empty());
            fllm_compose_free(p);
        }
    }
    #[test]
    fn repeated_create_destroy() {
        unsafe {
            for _ in 0..100 {
                let p = fllm_compose_new(c"C".as_ptr());
                fllm_compose_reset(&mut *p);
                fllm_compose_free(p);
            }
        }
    }
}

#[cfg(test)]
mod long_result {
    use super::*;
    unsafe extern "C" {
        fn xkb_compose_table_new_from_buffer(
            context: *mut c_void,
            buffer: *const c_char,
            length: usize,
            locale: *const c_char,
            format: u32,
            flags: u32,
        ) -> *mut c_void;
    }
    #[test]
    fn result_longer_than_old_fixed_buffer_is_complete() {
        unsafe {
            let context = xkb_context_new(0);
            assert!(!context.is_null());
            let expected = "é".repeat(80);
            let source = format!("<Multi_key> <x> : \"{expected}\"\n");
            let table = xkb_compose_table_new_from_buffer(
                context,
                source.as_ptr().cast(),
                source.len(),
                c"en_US.UTF-8".as_ptr(),
                1,
                0,
            );
            assert!(!table.is_null());
            let state = xkb_compose_state_new(table, 0);
            assert!(!state.is_null());
            let mut c = Compose {
                context,
                table,
                state,
                text: Vec::new(),
            };
            assert_eq!(fllm_compose_feed(&mut c, 0xff20), 1);
            assert_eq!(fllm_compose_feed(&mut c, 0x78), 2);
            assert_eq!(c.text, expected.as_bytes());
        }
    }
}
