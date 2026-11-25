// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Stock sd-login observation for greeter startup only. This is not authority to
//! reuse, unlock or authenticate a desktop. -1 is unknown, 0 no active desktop,
//! 1 active user desktop. See sd_seat_get_active(3) for -ENODATA semantics.
use std::{
    ffi::{c_char, c_int, CStr},
    ptr,
};
#[link(name = "systemd")]
unsafe extern "C" {
    fn sd_seat_get_active(seat: *const c_char, session: *mut *mut c_char, uid: *mut u32) -> c_int;
    fn sd_session_get_class(session: *const c_char, class: *mut *mut c_char) -> c_int;
    fn sd_session_get_type(session: *const c_char, kind: *mut *mut c_char) -> c_int;
    fn free(p: *mut std::ffi::c_void);
}
struct Owned(*mut c_char);
impl Drop for Owned {
    fn drop(&mut self) {
        unsafe { free(self.0.cast()) }
    }
}
impl Owned {
    fn bytes(&self) -> Option<&[u8]> {
        if self.0.is_null() {
            None
        } else {
            Some(unsafe { CStr::from_ptr(self.0) }.to_bytes())
        }
    }
}
fn classify(
    active: i32,
    class_result: i32,
    kind_result: i32,
    class: Option<&[u8]>,
    kind: Option<&[u8]>,
) -> i32 {
    if active == -61 {
        return 0;
    } // Existing seat has no ACTIVE field: ENODATA.
    if active < 0 || class_result < 0 || kind_result < 0 {
        return -1;
    }
    match (class, kind) {
        (Some(class), Some(kind)) if !class.is_empty() && !kind.is_empty() => i32::from(
            matches!(class, b"user" | b"user-early") && matches!(kind, b"wayland" | b"x11"),
        ),
        _ => -1,
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_active_desktop_state(seat: *const c_char) -> i32 {
    if seat.is_null() || CStr::from_ptr(seat).to_bytes().is_empty() {
        return -1;
    }
    let mut session = Owned(ptr::null_mut());
    let mut class = Owned(ptr::null_mut());
    let mut kind = Owned(ptr::null_mut());
    let active = sd_seat_get_active(seat, &mut session.0, ptr::null_mut());
    if active < 0 {
        return classify(active, -1, -1, None, None);
    }
    if session.0.is_null() {
        return -1;
    }
    let class_result = sd_session_get_class(session.0, &mut class.0);
    let kind_result = sd_session_get_type(session.0, &mut kind.0);
    classify(
        active,
        class_result,
        kind_result,
        class.bytes(),
        kind.bytes(),
    )
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn disappearing_or_unreadable_metadata_never_claims_idle() {
        for error in [-6, -2, -12, -22] {
            assert_eq!(classify(error, 0, 0, None, None), -1);
        }
        assert_eq!(classify(-61, -1, -1, None, None), 0);
        assert_eq!(classify(0, -2, 0, None, Some(b"wayland")), -1);
        assert_eq!(classify(0, 0, -2, Some(b"user"), None), -1);
        assert_eq!(classify(0, 0, 0, None, None), -1);
    }
    #[test]
    fn exact_user_graphical_classes_preserve_original_filter() {
        for class in [b"user".as_slice(), b"user-early"] {
            for kind in [b"wayland".as_slice(), b"x11"] {
                assert_eq!(classify(0, 0, 0, Some(class), Some(kind)), 1);
            }
        }
        for class in [b"greeter".as_slice(), b"background"] {
            assert_eq!(classify(0, 0, 0, Some(class), Some(b"wayland")), 0);
        }
        assert_eq!(classify(0, 0, 0, Some(b"user"), Some(b"tty")), 0);
    }
}
