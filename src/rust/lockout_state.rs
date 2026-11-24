// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Read-only greeter observation. Selecting a user or losing the daemon
//! invalidates the previous reply; a ticking UI cannot renew its freshness.
use crate::{policy::fllm_lockout_countdown, Text};
use std::time::Instant;

pub struct LockoutState {
    user: Vec<u16>,
    serial: u32,
    remaining: i64,
    received: Option<Instant>,
}
impl Default for LockoutState {
    fn default() -> Self {
        Self {
            user: Vec::new(),
            serial: 0,
            remaining: -2,
            received: None,
        }
    }
}
impl LockoutState {
    fn invalidate(&mut self) {
        self.serial = self.serial.wrapping_add(1);
        self.remaining = -2;
        self.received = None;
    }
}
#[no_mangle]
pub extern "C" fn fllm_lockout_state_new() -> *mut LockoutState {
    Box::into_raw(Box::default())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_lockout_state_free(p: *mut LockoutState) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_lockout_select(p: &mut LockoutState, user: Text) -> bool {
    let user = user.copy();
    p.invalidate();
    p.user = user;
    !p.user.is_empty()
}
#[no_mangle]
pub extern "C" fn fllm_lockout_disconnect(p: &mut LockoutState) {
    p.invalidate();
}
#[no_mangle]
pub extern "C" fn fllm_lockout_user(p: &LockoutState) -> Text {
    Text::view(&p.user)
}
#[no_mangle]
pub extern "C" fn fllm_lockout_request(
    p: &mut LockoutState,
    connected: bool,
    serial: &mut u32,
) -> bool {
    if !connected || p.user.is_empty() {
        return false;
    }
    p.serial = p.serial.wrapping_add(1);
    *serial = p.serial;
    true
}
#[no_mangle]
pub extern "C" fn fllm_lockout_receive(p: &mut LockoutState, serial: u32, seconds: i64) -> bool {
    if serial != p.serial {
        return false;
    }
    p.remaining = seconds;
    p.received = Some(Instant::now());
    true
}
#[no_mangle]
pub extern "C" fn fllm_lockout_remaining(p: &LockoutState) -> i64 {
    let elapsed = p
        .received
        .map(|t| i64::try_from(t.elapsed().as_millis()).unwrap_or(i64::MAX));
    fllm_lockout_countdown(elapsed.is_some(), p.remaining, elapsed.unwrap_or_default())
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn user_change_and_disconnect_reject_old_replies() {
        unsafe {
            let mut p = LockoutState::default();
            assert!(fllm_lockout_select(&mut p, Text::view(&[97])));
            let mut serial = 0;
            assert!(fllm_lockout_request(&mut p, true, &mut serial));
            assert!(fllm_lockout_receive(&mut p, serial, 20));
            assert_eq!(fllm_lockout_remaining(&p), 20);
            fllm_lockout_select(&mut p, Text::view(&[98]));
            assert!(!fllm_lockout_receive(&mut p, serial, 0));
            assert_eq!(fllm_lockout_remaining(&p), -2);
            assert!(fllm_lockout_request(&mut p, true, &mut serial));
            fllm_lockout_disconnect(&mut p);
            assert!(!fllm_lockout_receive(&mut p, serial, 0));
            assert_eq!(p.user, [98]);
        }
    }
    #[test]
    fn empty_disconnected_and_expired_are_unknown() {
        unsafe {
            let mut p = LockoutState::default();
            let mut serial = 0;
            assert!(!fllm_lockout_request(&mut p, true, &mut serial));
            fllm_lockout_select(&mut p, Text::view(&[97]));
            assert!(!fllm_lockout_request(&mut p, false, &mut serial));
            fllm_lockout_request(&mut p, true, &mut serial);
            fllm_lockout_receive(&mut p, serial, 100);
            p.received = Instant::now().checked_sub(std::time::Duration::from_secs(16));
            assert_eq!(fllm_lockout_remaining(&p), -2);
        }
    }
}
