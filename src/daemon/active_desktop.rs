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
    fn sd_get_sessions(sessions: *mut *mut *mut c_char) -> c_int;
    fn sd_session_get_tty(session: *const c_char, tty: *mut *mut c_char) -> c_int;
    fn sd_session_get_state(session: *const c_char, state: *mut *mut c_char) -> c_int;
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

// Allocation observation only. Incomplete enumeration/metadata is occupied or
// unknown, never evidence that an existing terminal can be reused. This does
// not replace the original desktop inventory or authenticate any session.
struct Sessions(*mut *mut c_char);
impl Drop for Sessions {
    fn drop(&mut self) {
        if self.0.is_null() {
            return;
        }
        unsafe {
            let mut row = self.0;
            while !(*row).is_null() {
                free((*row).cast());
                row = row.add(1);
            }
            free(self.0.cast());
        }
    }
}
trait TerminalSessions {
    fn list(&mut self) -> Result<Vec<Vec<u8>>, ()>;
    fn tty(&mut self, session: &[u8]) -> Result<Option<Vec<u8>>, ()>;
    fn closing(&mut self, session: &[u8]) -> Result<bool, ()>;
}
struct SystemSessions;
impl TerminalSessions for SystemSessions {
    fn list(&mut self) -> Result<Vec<Vec<u8>>, ()> {
        let mut list = Sessions(ptr::null_mut());
        let count = unsafe { sd_get_sessions(&mut list.0) };
        if count < 0 || (count > 0 && list.0.is_null()) {
            return Err(());
        }
        let mut rows = Vec::new();
        for i in 0..count as usize {
            let row = unsafe { *list.0.add(i) };
            if row.is_null() {
                return Err(());
            }
            rows.push(unsafe { CStr::from_ptr(row) }.to_bytes().to_vec());
        }
        Ok(rows)
    }
    fn tty(&mut self, session: &[u8]) -> Result<Option<Vec<u8>>, ()> {
        let session = std::ffi::CString::new(session).map_err(|_| ())?;
        let mut tty = Owned(ptr::null_mut());
        match unsafe { sd_session_get_tty(session.as_ptr(), &mut tty.0) } {
            -61 => Ok(None), // ENODATA: session has no TTY.
            error if error < 0 => Err(()),
            _ => tty.bytes().map(|s| Some(s.to_vec())).ok_or(()),
        }
    }
    fn closing(&mut self, session: &[u8]) -> Result<bool, ()> {
        let session = std::ffi::CString::new(session).map_err(|_| ())?;
        let mut state = Owned(ptr::null_mut());
        if unsafe { sd_session_get_state(session.as_ptr(), &mut state.0) } < 0 {
            return Err(());
        }
        match state.bytes() {
            Some(bytes) if !bytes.is_empty() => Ok(bytes == b"closing"),
            _ => Err(()),
        }
    }
}
fn tty_occupancy(ops: &mut impl TerminalSessions, number: i32) -> i32 {
    if number <= 0 {
        return -1;
    }
    let Ok(sessions) = ops.list() else {
        return -1;
    };
    let expected = format!("tty{number}");
    let mut unknown = false;
    for session in sessions {
        match ops.tty(&session) {
            Ok(Some(tty)) if tty == expected.as_bytes() => match ops.closing(&session) {
                Ok(false) => return 1,
                Ok(true) => (),
                Err(()) => unknown = true,
            },
            Err(()) => unknown = true,
            _ => (),
        }
    }
    if unknown {
        -1
    } else {
        0
    }
}
#[no_mangle]
pub extern "C" fn fllm_tty_occupancy(number: i32) -> i32 {
    tty_occupancy(&mut SystemSessions, number)
}
#[cfg(test)]
mod terminal_tests {
    use super::*;
    struct Fake {
        list_ok: bool,
        tty: Result<Option<Vec<u8>>, ()>,
        closing: Result<bool, ()>,
    }
    impl TerminalSessions for Fake {
        fn list(&mut self) -> Result<Vec<Vec<u8>>, ()> {
            if self.list_ok {
                Ok(vec![b"original".to_vec()])
            } else {
                Err(())
            }
        }
        fn tty(&mut self, _: &[u8]) -> Result<Option<Vec<u8>>, ()> {
            self.tty.clone()
        }
        fn closing(&mut self, _: &[u8]) -> Result<bool, ()> {
            self.closing
        }
    }
    #[test]
    fn exact_terminal_closing_filter_and_unknown_are_distinct() {
        for (tty, closing, expected) in [
            (Ok(Some(b"tty7".to_vec())), Ok(false), 1),
            (Ok(Some(b"tty7".to_vec())), Ok(true), 0),
            (Ok(Some(b"tty7".to_vec())), Err(()), -1),
            (Ok(Some(b"tty70".to_vec())), Ok(false), 0),
            (Ok(None), Ok(false), 0),
            (Err(()), Ok(false), -1),
        ] {
            assert_eq!(
                tty_occupancy(
                    &mut Fake {
                        list_ok: true,
                        tty,
                        closing
                    },
                    7
                ),
                expected
            );
        }
        let mut f = Fake {
            list_ok: false,
            tty: Ok(None),
            closing: Ok(false),
        };
        assert_eq!(tty_occupancy(&mut f, 7), -1);
        assert_eq!(tty_occupancy(&mut f, 0), -1);
    }
    #[test]
    fn live_terminal_observation_is_read_only_and_leaves_no_fds() {
        // No VT open, activate or session operation. Multiple stable reads must
        // release every system-allocated list and string.
        let before = std::fs::read_dir("/proc/self/fd").unwrap().count();
        for _ in 0..100 {
            assert!((-1..=1).contains(&fllm_tty_occupancy(63)));
        }
        let after = std::fs::read_dir("/proc/self/fd").unwrap().count();
        assert_eq!(after, before);
    }
}

unsafe extern "C" {
    fn fllm_vt_current() -> i32;
    fn fllm_vt_open(number: i32) -> i32;
    fn fllm_vt_allocate(descriptor: *mut i32) -> i32;
}
fn select_terminal(
    initial: i32,
    observed: bool,
    mut occupancy: impl FnMut(i32) -> i32,
    mut current: impl FnMut() -> i32,
) -> Option<i32> {
    if !observed || occupancy(initial) == 0 {
        return Some(initial);
    }
    let active = current();
    if active > 0 && occupancy(active) == 0 {
        Some(active)
    } else {
        None
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_vt_available(
    initial: i32,
    observed: bool,
    descriptor: *mut i32,
) -> i32 {
    if descriptor.is_null() {
        return -1;
    }
    *descriptor = -1;
    if let Some(number) =
        select_terminal(initial, observed, |number| fllm_tty_occupancy(number), || fllm_vt_current())
    {
        *descriptor = fllm_vt_open(number);
        if *descriptor >= 0 {
            number
        } else {
            -1
        }
    } else {
        fllm_vt_allocate(descriptor)
    }
}
#[cfg(test)]
mod allocation_tests {
    use super::*;
    #[test]
    fn unknown_never_selects_an_existing_terminal_and_no_logind_fallback_is_preserved() {
        for unknown in [-1, 1] {
            assert_eq!(select_terminal(1, true, |_| unknown, || 7), None);
            assert_eq!(
                select_terminal(1, true, |vt| if vt == 7 { 0 } else { unknown }, || 7),
                Some(7)
            );
        }
        assert_eq!(
            select_terminal(1, true, |_| 0, || panic!("initial should win")),
            Some(1)
        );
        assert_eq!(
            select_terminal(1, false, |_| panic!("no logind"), || panic!("initial")),
            Some(1)
        );
        assert_eq!(select_terminal(1, true, |_| 1, || -1), None);
    }
}
