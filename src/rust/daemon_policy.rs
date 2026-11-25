// SPDX-FileCopyrightText: 2013 Abdurrahman AVCI <abdurrahmanavci@gmail.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Manager-local IDs and original first-login/autologin selection. This state
//! grants no desktop reuse or authentication authority.
use crate::Text;
#[derive(Default)]
pub struct Manager {
    next: i32,
    first_boot: Option<bool>,
}
#[derive(Default)]
pub struct Seat {
    claimed: bool,
    startup_observed: bool,
    startup_consumed: bool,
    wait_generation: u64,
    wait_session: Vec<u16>,
    wait_ended: bool,
    wait_consumed: bool,
    user: Vec<u16>,
    session: Vec<u16>,
}
#[repr(C)]
pub struct AutoLogin {
    first: bool,
    per_seat: bool,
    global_relogin: bool,
    seat_relogin: bool,
    retained_failure: bool,
    global_user: Text,
    global_session: Text,
    seat_user: Text,
    seat_session: Text,
}
#[no_mangle]
pub extern "C" fn fllm_manager_policy_new() -> *mut Manager {
    Box::into_raw(Box::default())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_manager_policy_free(p: *mut Manager) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_manager_policy_session(p: &mut Manager) -> i32 {
    let Some(next) = p.next.checked_add(1) else {
        return -1;
    };
    let result = p.next;
    p.next = next;
    result
}
#[no_mangle]
pub extern "C" fn fllm_manager_policy_boot(p: &Manager) -> i32 {
    p.first_boot.map_or(-1, |first| i32::from(first))
}
#[no_mangle]
pub extern "C" fn fllm_manager_policy_observe_boot(
    p: &mut Manager,
    valid: bool,
    count: u64,
) -> bool {
    // Preserve the existing sticky treat-as-first-boot fallback for unavailable
    // SoftRebootsCount. This is configuration policy, never saved authentication.
    *p.first_boot.get_or_insert(!valid || count == 0)
}
#[no_mangle]
pub extern "C" fn fllm_seat_policy_new() -> *mut Seat {
    Box::into_raw(Box::default())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seat_policy_free(p: *mut Seat) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_seat_policy_first(p: &mut Seat) -> bool {
    if p.claimed {
        false
    } else {
        p.claimed = true;
        true
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seat_policy_autologin(p: &mut Seat, c: &AutoLogin) {
    p.user.clear();
    p.session.clear();
    if c.per_seat {
        if c.first || c.seat_relogin {
            p.user = c.seat_user.copy();
            p.session = c.seat_session.copy();
        }
    } else if c.first || c.global_relogin {
        p.user = c.global_user.copy();
        p.session = c.global_session.copy();
    }
    if c.retained_failure {
        p.user.clear();
    }
}
#[no_mangle]
pub extern "C" fn fllm_seat_policy_text(p: &Seat, field: u32) -> Text {
    Text::view(if field == 0 { &p.user } else { &p.session })
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn first_boot_fallback_is_sticky_and_seats_claim_independently() {
        for (valid, count, expected) in [(true, 0, true), (true, 2, false), (false, 0, true)] {
            let mut m = Manager::default();
            assert_eq!(fllm_manager_policy_boot(&m), -1);
            assert_eq!(
                fllm_manager_policy_observe_boot(&mut m, valid, count),
                expected
            );
            assert_eq!(
                fllm_manager_policy_observe_boot(&mut m, true, if expected { 1 } else { 0 }),
                expected
            );
            for _ in 0..2 {
                let mut seat = Seat::default();
                assert!(fllm_seat_policy_first(&mut seat));
                assert!(!fllm_seat_policy_first(&mut seat));
            }
        }
    }
    #[test]
    fn per_seat_autologin_never_falls_back_and_retained_errors_require_manual_attempt() {
        let global: Vec<_> = "global".encode_utf16().collect();
        let local: Vec<_> = "local".encode_utf16().collect();
        let session: Vec<_> = "plasma.desktop".encode_utf16().collect();
        let mut p = Seat::default();
        for per_seat in [false, true] {
            for first in [false, true] {
                for relogin in [false, true] {
                    for failed in [false, true] {
                        let c = AutoLogin {
                            first,
                            per_seat,
                            global_relogin: relogin,
                            seat_relogin: relogin,
                            retained_failure: failed,
                            global_user: Text::view(&global),
                            global_session: Text::view(&session),
                            seat_user: Text::view(&local),
                            seat_session: Text::view(&session),
                        };
                        unsafe { fllm_seat_policy_autologin(&mut p, &c) };
                        assert_eq!(
                            p.user,
                            if !failed && (first || relogin) {
                                if per_seat {
                                    local.clone()
                                } else {
                                    global.clone()
                                }
                            } else {
                                Vec::new()
                            }
                        );
                    }
                }
            }
        }
        let c = AutoLogin {
            first: true,
            per_seat: true,
            global_relogin: true,
            seat_relogin: true,
            retained_failure: false,
            global_user: Text::view(&global),
            global_session: Text::view(&session),
            seat_user: Text::view(&[]),
            seat_session: Text::view(&session),
        };
        unsafe { fllm_seat_policy_autologin(&mut p, &c) };
        assert!(p.user.is_empty());
    }
    #[test]
    fn session_ids_never_wrap_or_reuse_within_original_manager() {
        let mut m = Manager::default();
        for n in 0..100_000 {
            assert_eq!(fllm_manager_policy_session(&mut m), n);
        }
        m.next = i32::MAX;
        assert_eq!(fllm_manager_policy_session(&mut m), -1);
        assert_eq!(fllm_manager_policy_session(&mut m), -1);
    }
}

// Greeter restoration is separate from successful authentication/activation.
// An unavailable observation is never evidence that a desktop has ended.
impl Seat {
    fn startup(&mut self, active: i32) -> i32 {
        if self.startup_consumed {
            return 0;
        }
        let first = !self.startup_observed;
        self.startup_observed = true;
        if active != 0 {
            return 0;
        }
        self.startup_consumed = true;
        if first {
            1
        } else {
            2
        }
    }
}
#[no_mangle]
pub extern "C" fn fllm_seat_policy_startup(p: &mut Seat, active: i32) -> i32 {
    p.startup(active)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seat_policy_wait(p: &mut Seat, session: Text) -> u64 {
    let Some(next) = p.wait_generation.checked_add(1) else {
        return 0;
    };
    p.wait_generation = next;
    p.wait_session = session.copy();
    p.wait_ended = false;
    p.wait_consumed = false;
    next
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seat_policy_removed(p: &mut Seat, generation: u64, id: Text) {
    if generation == p.wait_generation
        && !p.wait_consumed
        && !p.wait_session.is_empty()
        && p.wait_session == id.copy()
    {
        p.wait_ended = true;
    }
}
#[no_mangle]
pub extern "C" fn fllm_seat_policy_probe(p: &mut Seat, generation: u64, confirmed_missing: bool) {
    if generation == p.wait_generation && !p.wait_consumed && confirmed_missing {
        p.wait_ended = true;
    }
}
#[no_mangle]
pub extern "C" fn fllm_seat_policy_resume(
    p: &mut Seat,
    generation: u64,
    active: i32,
    empty: bool,
) -> bool {
    if generation == 0
        || generation != p.wait_generation
        || p.wait_consumed
        || !p.wait_ended
        || active != 0
        || !empty
    {
        return false;
    }
    p.wait_consumed = true;
    p.wait_session.clear();
    true
}
#[cfg(test)]
mod restoration_tests {
    use super::*;
    #[test]
    fn initial_unknown_or_existing_desktop_never_autologins_on_later_start() {
        for state in [-1, 1] {
            let mut seat = Seat::default();
            assert_eq!(seat.startup(state), 0);
            assert_eq!(seat.startup(-1), 0);
            assert_eq!(seat.startup(0), 2);
            assert_eq!(seat.startup(0), 0);
        }
        let mut seat = Seat::default();
        assert_eq!(seat.startup(0), 1);
        assert_eq!(seat.startup(0), 0);
    }
    #[test]
    fn original_logout_and_known_idle_are_both_required_to_restore_greeter() {
        let mut s = Seat::default();
        let id: Vec<_> = "30".encode_utf16().collect();
        let other: Vec<_> = "31".encode_utf16().collect();
        let original = unsafe { fllm_seat_policy_wait(&mut s, Text::view(&id)) };
        fllm_seat_policy_probe(&mut s, original, false);
        assert!(!fllm_seat_policy_resume(&mut s, original, 0, true));
        unsafe { fllm_seat_policy_removed(&mut s, original, Text::view(&other)) };
        assert!(!fllm_seat_policy_resume(&mut s, original, 0, true));
        unsafe { fllm_seat_policy_removed(&mut s, original, Text::view(&id)) };
        for state in [-1, 1] {
            assert!(!fllm_seat_policy_resume(&mut s, original, state, true));
        }
        assert!(!fllm_seat_policy_resume(&mut s, original, 0, false));
        assert!(fllm_seat_policy_resume(&mut s, original, 0, true));
        assert!(!fllm_seat_policy_resume(&mut s, original, 0, true));
        let next = unsafe { fllm_seat_policy_wait(&mut s, Text::view(&other)) };
        fllm_seat_policy_probe(&mut s, original, true);
        assert!(!fllm_seat_policy_resume(&mut s, next, 0, true));
        fllm_seat_policy_probe(&mut s, next, true);
        assert!(fllm_seat_policy_resume(&mut s, next, 0, true));
    }
}

// These decisions retain the existing local-login policy. They do not discover
// desktops or replace the independently validated original reuse pin.
#[no_mangle]
pub unsafe extern "C" fn fllm_seat_greeter_user(user: Text) -> bool {
    user.copy() == "flufflinuxlogin".encode_utf16().collect::<Vec<_>>()
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seat_greeter_match(
    service: Text,
    seat: Text,
    requested: Text,
) -> bool {
    service.copy() == "plasmalogin-greeter".encode_utf16().collect::<Vec<_>>()
        && seat.copy() == requested.copy()
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seat_tty_fallback(seat: Text, accessible: bool) -> bool {
    accessible && String::from_utf16(&seat.copy()).is_ok_and(|s| s.eq_ignore_ascii_case("seat0"))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seat_activate(
    session: Text,
    context: *mut std::ffi::c_void,
    step: unsafe extern "C" fn(*mut std::ffi::c_void, u32) -> bool,
) -> bool {
    if session.len == 0 {
        return false;
    }
    // 0 rechecks the original Qt objects and authenticated attempt. No Rust
    // state/reference is held across a potentially reentrant native bus call.
    for action in [1, 2] {
        if !step(context, 0) || !step(context, action) || !step(context, 0) {
            return false;
        }
    }
    true
}
#[cfg(test)]
mod activation_tests {
    use super::*;
    #[derive(Default)]
    struct Fixture {
        calls: Vec<u32>,
        live: bool,
        fail: u32,
        retire: u32,
    }
    unsafe extern "C" fn call(p: *mut std::ffi::c_void, action: u32) -> bool {
        let f = &mut *p.cast::<Fixture>();
        if action == 0 {
            return f.live;
        }
        f.calls.push(action);
        if f.retire == action {
            f.live = false;
        }
        f.fail != action
    }
    fn run(f: &mut Fixture) -> bool {
        let session: Vec<_> = "original".encode_utf16().collect();
        unsafe { fllm_seat_activate(Text::view(&session), (f as *mut Fixture).cast(), call) }
    }
    #[test]
    fn activation_cannot_continue_after_original_attempt_retires() {
        for live in [false, true] {
            for retire in [0, 1, 2] {
                for fail in [0, 1, 2] {
                    let mut f = Fixture {
                        live,
                        retire,
                        fail,
                        ..Default::default()
                    };
                    assert_eq!(run(&mut f), live && retire == 0 && fail == 0);
                    assert_eq!(
                        f.calls,
                        if !live {
                            vec![]
                        } else if fail == 1 || retire == 1 {
                            vec![1]
                        } else {
                            vec![1, 2]
                        }
                    );
                }
            }
        }
    }
    #[test]
    fn greeter_selection_preserves_account_service_seat_and_fallback_rules() {
        fn text(s: &str) -> Vec<u16> {
            s.encode_utf16().collect()
        }
        unsafe {
            for user in ["flufflinuxlogin", "Flufflinuxlogin", "root", ""] {
                assert_eq!(
                    fllm_seat_greeter_user(Text::view(&text(user))),
                    user == "flufflinuxlogin"
                );
            }
            for service in ["plasmalogin-greeter", "fnrdp-host-session", ""] {
                for seat in ["seat0", "seat1", ""] {
                    assert_eq!(
                        fllm_seat_greeter_match(
                            Text::view(&text(service)),
                            Text::view(&text(seat)),
                            Text::view(&text("seat0"))
                        ),
                        service == "plasmalogin-greeter" && seat == "seat0"
                    );
                }
            }
            for seat in ["seat0", "SEAT0", "seat1", ""] {
                for exists in [false, true] {
                    assert_eq!(
                        fllm_seat_tty_fallback(Text::view(&text(seat)), exists),
                        exists && (seat == "seat0" || seat == "SEAT0")
                    );
                }
            }
        }
    }
}
