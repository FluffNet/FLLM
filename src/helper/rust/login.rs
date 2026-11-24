// SPDX-FileCopyrightText: 2013 Martin Bříza <mbriza@redhat.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Original local-helper PAM ordering. This is the existing single handle, not
//! a new authentication actor or a change to the installed PAM stack.
use super::*;
const ESTABLISH: i32 = 2;
const DELETE: i32 = 4;
const AUTH_ERROR: u32 = 2;
const INTERNAL_ERROR: u32 = 3;

#[derive(Default)]
pub(super) struct State {
    authenticated: bool,
    auth_attempted: bool,
    open_attempted: bool,
    credentials: bool,
    cleanup: Option<i32>,
    error_kind: u32,
}
impl<A: Api> Session<A> {
    unsafe fn login_authenticate(&mut self) -> bool {
        self.login.error_kind = AUTH_ERROR;
        if self.login.auth_attempted || self.login.cleanup.is_some() {
            self.result = SYSTEM_ERR;
            return false;
        }
        self.login.auth_attempted = true;
        self.login.authenticated = self.call(0, 0) && self.call(1, 0);
        self.login.authenticated
    }
    unsafe fn login_open(
        &mut self,
        tty: *const c_char,
        display: *const c_char,
        env: &[*const c_char],
    ) -> bool {
        self.login.error_kind = INTERNAL_ERROR;
        if !self.login.authenticated
            || self.login.open_attempted
            || self.login.cleanup.is_some()
            || self.handle.is_null()
            || self.end_attempted
            || env.iter().any(|s| s.is_null())
        {
            self.result = SYSTEM_ERR;
            return false;
        }
        self.login.open_attempted = true;
        self.login.error_kind = AUTH_ERROR;
        if !self.call(3, ESTABLISH) {
            return false;
        }
        self.login.credentials = true;
        self.login.error_kind = INTERNAL_ERROR;
        // Linux PAM_TTY and PAM_XDISPLAY. Their ABI values are checked by the
        // Qt adapter against the system headers used for the same helper build.
        for (kind, value) in [(3, tty), (11, display)] {
            if !value.is_null() {
                self.result = self.api.set_item(self.handle, kind, value.cast());
                if self.result != SUCCESS {
                    return false;
                }
            }
        }
        for value in env {
            self.result = self.api.put_env(self.handle, *value);
            if self.result != SUCCESS {
                return false;
            }
        }
        self.call(4, 0)
    }
    unsafe fn login_cleanup(&mut self) -> bool {
        // Never retry potentially partially completed cleanup. Preserve the
        // first actual failure even if the following delete returns success.
        if let Some(result) = self.login.cleanup {
            self.result = result;
            return result == SUCCESS;
        }
        let mut result = SUCCESS;
        if self.open && !self.call(5, 0) {
            result = self.result;
        }
        if self.login.credentials {
            if !self.call(3, DELETE) {
                if result == SUCCESS {
                    result = self.result;
                }
            } else {
                self.login.credentials = false;
            }
        }
        self.login.cleanup = Some(result);
        self.login.error_kind = INTERNAL_ERROR;
        self.result = result;
        result == SUCCESS
    }
}
fn service(user: Option<&CStr>, greeter: bool, automatic: bool) -> &'static CStr {
    if greeter && user == Some(c"flufflinuxlogin") {
        c"plasmalogin-greeter"
    } else if automatic {
        c"plasmalogin-autologin"
    } else {
        c"plasmalogin"
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_login_start(
    p: &mut Session,
    user: *const c_char,
    greeter: bool,
    automatic: bool,
) -> bool {
    p.login.error_kind = INTERNAL_ERROR;
    p.start(
        service(
            if user.is_null() {
                None
            } else {
                Some(CStr::from_ptr(user))
            },
            greeter,
            automatic,
        )
        .as_ptr(),
        user,
    )
}
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_login_authenticate(p: &mut Session) -> bool {
    p.login_authenticate()
}
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_login_open(
    p: &mut Session,
    tty: *const c_char,
    display: *const c_char,
    env: *const *const c_char,
    count: usize,
) -> bool {
    if (env.is_null() && count != 0)
        || count > isize::MAX as usize / std::mem::size_of::<*const c_char>()
    {
        p.result = SYSTEM_ERR;
        p.login.error_kind = INTERNAL_ERROR;
        return false;
    }
    p.login_open(
        tty,
        display,
        if count == 0 {
            &[]
        } else {
            std::slice::from_raw_parts(env, count)
        },
    )
}
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_login_cleanup(p: &mut Session) -> bool {
    p.login_cleanup()
}
#[no_mangle]
pub extern "C" fn fllm_pam_login_error_kind(p: &Session) -> u32 {
    p.login.error_kind
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::{cell::RefCell, collections::VecDeque, rc::Rc};
    #[derive(Default)]
    struct Log {
        operations: Vec<String>,
        results: VecDeque<i32>,
    }
    struct Fake(Rc<RefCell<Log>>);
    impl Fake {
        fn record(&self, text: String) -> i32 {
            let mut log = self.0.borrow_mut();
            log.operations.push(text);
            log.results.pop_front().unwrap_or(SUCCESS)
        }
    }
    impl Api for Fake {
        unsafe fn start(
            &mut self,
            s: *const c_char,
            _: *const c_char,
            _: *const Conversation,
            out: *mut *mut c_void,
        ) -> i32 {
            *out = std::ptr::NonNull::<u8>::dangling().as_ptr().cast();
            self.record(CStr::from_ptr(s).to_string_lossy().into_owned())
        }
        unsafe fn call(&mut self, _: *mut c_void, op: u32, flags: i32) -> i32 {
            self.record(format!("call:{op}:{flags}"))
        }
        unsafe fn set_item(&mut self, _: *mut c_void, kind: i32, v: *const c_void) -> i32 {
            self.record(format!(
                "item:{kind}:{}",
                CStr::from_ptr(v.cast()).to_string_lossy()
            ))
        }
        unsafe fn put_env(&mut self, _: *mut c_void, v: *const c_char) -> i32 {
            self.record(format!("env:{}", CStr::from_ptr(v).to_string_lossy()))
        }
    }
    unsafe extern "C" fn refuse(
        _: i32,
        _: *const *const c_void,
        _: *mut *mut c_void,
        _: *mut c_void,
    ) -> i32 {
        19
    }
    fn fixture() -> (Session<Fake>, Rc<RefCell<Log>>) {
        let log = Rc::new(RefCell::new(Log::default()));
        let mut p = Session::new(
            Fake(log.clone()),
            Conversation {
                callback: Some(refuse),
                data: ptr::null_mut(),
            },
        );
        unsafe {
            assert!(p.start(c"fixture-only".as_ptr(), c"dummy".as_ptr()));
        }
        (p, log)
    }
    #[test]
    fn exact_original_service_selection() {
        assert_eq!(
            service(Some(c"flufflinuxlogin"), true, true),
            c"plasmalogin-greeter"
        );
        assert_eq!(
            service(Some(c"flufflinuxlogin"), false, true),
            c"plasmalogin-autologin"
        );
        assert_eq!(service(Some(c"other"), true, false), c"plasmalogin");
        assert_eq!(service(None, false, false), c"plasmalogin");
    }
    #[test]
    fn one_authentication_original_configuration_and_cleanup_order() {
        let (mut p, log) = fixture();
        unsafe {
            assert!(p.login_authenticate());
            assert!(p.login_open(
                c"/dev/tty7".as_ptr(),
                c":0".as_ptr(),
                &[c"NAME=value".as_ptr()]
            ));
            assert!(!p.login_authenticate());
            assert!(!p.login_open(ptr::null(), ptr::null(), &[]));
            assert!(p.login_cleanup());
            assert!(p.login_cleanup());
        }
        drop(p);
        assert_eq!(
            log.borrow().operations,
            [
                "fixture-only",
                "call:0:0",
                "call:1:0",
                "call:3:2",
                "item:3:/dev/tty7",
                "item:11::0",
                "env:NAME=value",
                "call:4:0",
                "call:5:0",
                "call:3:4",
                "call:6:0"
            ]
        );
    }
    #[test]
    fn authentication_or_account_failure_never_opens_session() {
        for results in [vec![7], vec![0, 6], vec![0, NEW_AUTHTOK, 20]] {
            let (mut p, log) = fixture();
            log.borrow_mut().results.extend(results);
            unsafe {
                assert!(!p.login_authenticate());
                assert!(!p.login_open(ptr::null(), ptr::null(), &[]));
                assert!(p.login_cleanup());
            }
            assert!(!log
                .borrow()
                .operations
                .iter()
                .any(|s| s.starts_with("call:3") || s.starts_with("call:4")));
        }
    }
    #[test]
    fn each_configuration_failure_stops_and_cleans_established_credentials() {
        for failed in 0..5 {
            let (mut p, log) = fixture();
            unsafe {
                assert!(p.login_authenticate());
            }
            log.borrow_mut().results.extend((0..5).map(|i| {
                if i == failed {
                    SYSTEM_ERR
                } else {
                    SUCCESS
                }
            }));
            unsafe {
                assert!(!p.login_open(
                    c"tty".as_ptr(),
                    c"display".as_ptr(),
                    &[c"KEY=value".as_ptr()]
                ));
            }
            assert_eq!(
                p.login.error_kind,
                if failed == 0 {
                    AUTH_ERROR
                } else {
                    INTERNAL_ERROR
                }
            );
            log.borrow_mut().results.clear();
            let before = log.borrow().operations.len();
            unsafe {
                assert!(p.login_cleanup());
                assert!(p.login_cleanup());
            }
            assert_eq!(
                &log.borrow().operations[before..],
                if failed == 0 {
                    vec![]
                } else {
                    vec!["call:3:4"]
                }
            );
            assert!(!p.open);
        }
    }
    #[test]
    fn failed_close_or_delete_is_retained_without_repeated_side_effects() {
        for results in [[SYSTEM_ERR, SUCCESS], [SUCCESS, 17], [SYSTEM_ERR, 17]] {
            let (mut p, log) = fixture();
            unsafe {
                assert!(p.login_authenticate());
                assert!(p.login_open(ptr::null(), ptr::null(), &[]));
            }
            log.borrow_mut().results.extend(results);
            unsafe {
                assert!(!p.login_cleanup());
            }
            let first = if results[0] != SUCCESS {
                results[0]
            } else {
                results[1]
            };
            assert_eq!(p.result, first);
            assert_eq!(p.open, results[0] != SUCCESS);
            let count = log.borrow().operations.len();
            unsafe {
                assert!(!p.login_cleanup());
            }
            assert_eq!(p.result, first);
            assert_eq!(log.borrow().operations.len(), count);
        }
    }
}
