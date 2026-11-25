// SPDX-FileCopyrightText: 2014-2015 Pier Luigi Fiorini <pierluigi.fiorini@gmail.com>
// SPDX-FileCopyrightText: 2014 Martin Briza <mbriza@redhat.com>
// SPDX-FileCopyrightText: 2013 Abdurrahman AVCI <abdurrahmanavci@gmail.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Original daemon display state. Reuse cleanup delegates to the existing policy;
//! successful authentication alone never marks the selected desktop activated.
use std::{
    ptr,
    sync::atomic::{compiler_fence, Ordering},
};
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Text {
    data: *const u16,
    len: usize,
}
impl Text {
    unsafe fn copy(self) -> Vec<u16> {
        if self.len == 0 {
            vec![]
        } else {
            std::slice::from_raw_parts(self.data, self.len).to_vec()
        }
    }
    fn view(v: &[u16]) -> Self {
        Self {
            data: v.as_ptr(),
            len: v.len(),
        }
    }
}
#[derive(Default)]
struct Secret(Vec<u16>);
impl Secret {
    fn clear(&mut self) {
        for byte in &mut self.0 {
            unsafe { ptr::write_volatile(byte, 0) };
        }
        compiler_fence(Ordering::SeqCst);
        self.0.clear();
    }
}
impl Drop for Secret {
    fn drop(&mut self) {
        self.clear();
    }
}
#[derive(Default)]
pub struct Display {
    started: bool,
    generation: u64,
    queued: bool,
    attempt: u64,
    phase: u32,
    session_started: bool,
    password: Secret,
    session: Vec<u16>,
    reuse: Vec<u16>,
    reuse_pin: Vec<u16>,
    reuse_type: Vec<u16>,
    activated: bool,
    autologin_user: Vec<u16>,
}
impl Display {
    fn begin(&mut self) -> u64 {
        if self.started {
            return 0;
        }
        let Some(next) = self.generation.checked_add(1) else {
            return 0;
        };
        self.generation = next;
        self.started = true;
        self.queued = false;
        self.phase = 0;
        self.session_started = false;
        self.password.clear();
        self.reuse.clear();
        self.reuse_pin.clear();
        self.reuse_type.clear();
        self.activated = false;
        next
    }
    fn stop(&mut self) -> bool {
        let active = std::mem::replace(&mut self.started, false);
        self.queued = false;
        self.phase = 0;
        self.password.clear();
        active
    }
    fn prepare(&mut self, busy: bool, valid: bool, kind: bool, exec: bool) -> i32 {
        if !self.started || busy || self.phase != 0 {
            return 1;
        }
        if !valid {
            return 2;
        }
        if !kind {
            return 3;
        }
        if !exec {
            return 4;
        }
        let Some(next) = self.attempt.checked_add(1) else {
            return 1;
        };
        self.attempt = next;
        self.phase = 1;
        self.password.clear();
        self.reuse.clear();
        self.reuse_pin.clear();
        self.reuse_type.clear();
        self.activated = false;
        self.session_started = false;
        0
    }
    fn current(&self, attempt: u64) -> bool {
        self.started && attempt != 0 && attempt == self.attempt && self.phase != 0
    }
    fn helper_finished(&mut self, status: i32) -> bool {
        self.password.clear();
        self.phase = 0;
        self.session_started = false;
        match super::session_reuse::fllm_reuse_cleanup(!self.reuse.is_empty(), self.activated) {
            1 => true,
            0 => {
                self.reuse.clear();
                self.reuse_pin.clear();
                self.reuse_type.clear();
                false
            }
            _ => status != 1,
        }
    }
}
#[no_mangle]
pub extern "C" fn fllm_display_new() -> *mut Display {
    Box::into_raw(Box::new(Display::default()))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_display_free(p: *mut Display) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_display_begin(p: &mut Display) -> u64 {
    p.begin()
}
#[no_mangle]
pub extern "C" fn fllm_display_stop(p: &mut Display) -> bool {
    p.stop()
}
#[no_mangle]
pub extern "C" fn fllm_display_queue(p: &mut Display) -> u64 {
    if !p.started || p.queued {
        return 0;
    }
    p.queued = true;
    p.generation
}
#[no_mangle]
pub extern "C" fn fllm_display_take_queue(p: &mut Display, generation: u64) -> bool {
    if !p.started || !p.queued || p.generation != generation {
        return false;
    }
    p.queued = false;
    true
}
#[no_mangle]
pub extern "C" fn fllm_display_value(p: &Display, field: u32) -> u64 {
    match field {
        0 => u64::from(p.started),
        1 => u64::from(p.activated),
        2 => p.attempt,
        3 => u64::from(!p.reuse.is_empty()),
        4 => u64::from(p.phase != 0),
        _ => 0,
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_display_set_text(p: &mut Display, field: u32, value: Text) {
    match field {
        0 => {
            p.password.clear();
            p.password.0 = value.copy();
        }
        1 => p.session = value.copy(),
        2 => p.reuse = value.copy(),
        3 => p.autologin_user = value.copy(),
        4 => p.reuse_pin = value.copy(),
        5 => p.reuse_type = value.copy(),
        _ => (),
    }
}
#[no_mangle]
pub extern "C" fn fllm_display_text(p: &Display, field: u32) -> Text {
    Text::view(match field {
        0 => &p.password.0,
        1 => &p.session,
        2 => &p.reuse,
        3 => &p.autologin_user,
        4 => &p.reuse_pin,
        5 => &p.reuse_type,
        _ => &[],
    })
}
#[no_mangle]
pub extern "C" fn fllm_display_prepare(
    p: &mut Display,
    busy: bool,
    valid: bool,
    kind: bool,
    exec: bool,
) -> i32 {
    p.prepare(busy, valid, kind, exec)
}
#[no_mangle]
pub extern "C" fn fllm_display_prepared(p: &mut Display, attempt: u64, success: bool) -> bool {
    if !p.current(attempt) || p.phase != 1 {
        return false;
    }
    if success {
        p.phase = 2;
        true
    } else {
        p.phase = 0;
        p.password.clear();
        p.reuse.clear();
        p.reuse_pin.clear();
        p.reuse_type.clear();
        false
    }
}
#[no_mangle]
pub extern "C" fn fllm_display_current(p: &Display, attempt: u64) -> bool {
    p.current(attempt)
}
#[no_mangle]
pub extern "C" fn fllm_display_authenticated(p: &mut Display, success: bool) -> u64 {
    p.password.clear();
    if !p.started || p.phase != 2 {
        return 0;
    }
    p.phase = if success { 3 } else { 4 };
    p.attempt
}
#[no_mangle]
pub extern "C" fn fllm_display_activated(p: &mut Display, attempt: u64) -> bool {
    if !p.current(attempt)
        || p.phase != 3
        || p.reuse.is_empty()
        || p.reuse_pin.is_empty()
        || p.reuse_type.is_empty()
    {
        return false;
    }
    p.activated = true;
    true
}
#[no_mangle]
pub extern "C" fn fllm_display_helper_finished(p: &mut Display, status: i32) -> bool {
    p.helper_finished(status)
}
#[no_mangle]
pub extern "C" fn fllm_display_session_started(p: &mut Display, success: bool) -> u64 {
    if !p.started || p.phase != 3 {
        return 0;
    }
    p.session_started = success;
    if success {
        p.attempt
    } else {
        0
    }
}
#[no_mangle]
pub extern "C" fn fllm_display_cleanup_timer(p: &Display, attempt: u64) -> bool {
    p.current(attempt) && p.session_started
}
#[cfg(test)]
mod tests {
    use super::*;
    fn start() -> Display {
        let mut p = Display::default();
        assert_ne!(p.begin(), 0);
        p
    }
    #[test]
    fn stopped_and_replaced_displays_reject_old_queued_greeter_start() {
        let mut p = start();
        let old = fllm_display_queue(&mut p);
        assert_ne!(old, 0);
        assert_eq!(fllm_display_queue(&mut p), 0);
        assert!(p.stop());
        assert!(!p.stop());
        assert_ne!(p.begin(), old);
        let current = fllm_display_queue(&mut p);
        assert!(!fllm_display_take_queue(&mut p, old));
        assert!(fllm_display_take_queue(&mut p, current));
        assert!(!fllm_display_take_queue(&mut p, current));
    }
    #[test]
    fn reuse_requires_separate_activation_and_keeps_failed_attempts_on_greeter() {
        let mut p = start();
        assert_eq!(p.prepare(false, true, true, true), 0);
        p.reuse = "original".encode_utf16().collect();
        p.reuse_pin = "original-pin".encode_utf16().collect();
        p.reuse_type = "wayland".encode_utf16().collect();
        let a = p.attempt;
        assert!(fllm_display_prepared(&mut p, a, true));
        assert!(!fllm_display_activated(&mut p, a));
        assert_eq!(fllm_display_authenticated(&mut p, true), a);
        assert!(!p.helper_finished(0));
        assert!(p.reuse.is_empty());
        assert_eq!(p.prepare(false, true, true, true), 0);
        p.reuse = "original".encode_utf16().collect();
        p.reuse_pin = "original-pin".encode_utf16().collect();
        p.reuse_type = "wayland".encode_utf16().collect();
        let b = p.attempt;
        assert!(fllm_display_prepared(&mut p, b, true));
        fllm_display_authenticated(&mut p, true);
        assert!(!fllm_display_activated(&mut p, a));
        assert!(fllm_display_activated(&mut p, b));
        assert!(p.helper_finished(0));
        assert!(p.activated);
        assert!(!p.reuse.is_empty());
    }
    #[test]
    fn fresh_login_and_authentication_failure_preserve_original_cleanup_decisions() {
        let mut p = start();
        assert_eq!(p.prepare(false, true, true, true), 0);
        assert_eq!(p.prepare(false, true, true, true), 1);
        let a = p.attempt;
        assert!(fllm_display_prepared(&mut p, a, true));
        fllm_display_authenticated(&mut p, true);
        assert!(!fllm_display_activated(&mut p, a));
        assert!(!p.helper_finished(1));
        assert_eq!(p.prepare(false, true, true, true), 0);
        assert!(p.helper_finished(2));
    }
    #[test]
    fn simultaneous_displays_retain_independent_original_desktop_proofs() {
        let mut a = start();
        let mut b = start();
        for (p, id, pin) in [
            (&mut a, "desktop-a", "pin-a"),
            (&mut b, "desktop-b", "pin-b"),
        ] {
            assert_eq!(p.prepare(false, true, true, true), 0);
            p.reuse = id.encode_utf16().collect();
            p.reuse_pin = pin.encode_utf16().collect();
            p.reuse_type = "wayland".encode_utf16().collect();
            let attempt = p.attempt;
            assert!(fllm_display_prepared(p, attempt, true));
        }
        b.helper_finished(1);
        assert_eq!(a.reuse_pin, "pin-a".encode_utf16().collect::<Vec<_>>());
        assert!(!fllm_display_activated(&mut a, 1));
        fllm_display_authenticated(&mut a, false);
        assert_eq!(fllm_display_authenticated(&mut a, true), 0);
        assert!(!fllm_display_activated(&mut a, 1));
    }
    #[test]
    fn validation_and_delayed_cleanup_cannot_consume_replacement_attempt() {
        let mut p = start();
        for (valid, kind, exec, code) in [
            (false, true, true, 2),
            (true, false, true, 3),
            (true, true, false, 4),
        ] {
            assert_eq!(p.prepare(false, valid, kind, exec), code);
            assert_eq!(p.phase, 0);
        }
        assert_eq!(p.prepare(false, true, true, true), 0);
        p.password.0 = vec![65; 32];
        let a = p.attempt;
        assert!(fllm_display_prepared(&mut p, a, true));
        fllm_display_authenticated(&mut p, true);
        assert!(p.password.0.is_empty());
        assert_eq!(fllm_display_session_started(&mut p, true), a);
        assert!(fllm_display_cleanup_timer(&p, a));
        p.helper_finished(1);
        assert!(!fllm_display_cleanup_timer(&p, a));
        assert_eq!(p.prepare(false, true, true, true), 0);
        assert!(!p.current(a));
    }
}
