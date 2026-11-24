// SPDX-FileCopyrightText: 2013 Martin Bříza <mbriza@redhat.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Single-owner Linux PAM handle. Qt only supplies the existing conversation
//! callback and copies strings; no policy stack or authentication is changed.
use std::ffi::{c_char, c_int, c_void, CStr, CString};
use std::ptr;
mod login;
const SUCCESS: i32 = 0;
const SYSTEM_ERR: i32 = 4;
const NEW_AUTHTOK: i32 = 12;
const CHANGE_EXPIRED: i32 = 0x20;
const SILENT: i32 = 0x8000;
#[repr(C)]
pub struct Conversation {
    callback: Option<
        unsafe extern "C" fn(c_int, *const *const c_void, *mut *mut c_void, *mut c_void) -> c_int,
    >,
    data: *mut c_void,
}
#[link(name = "pam")]
unsafe extern "C" {
    fn pam_start(
        service: *const c_char,
        user: *const c_char,
        conv: *const Conversation,
        handle: *mut *mut c_void,
    ) -> c_int;
    fn pam_end(handle: *mut c_void, status: c_int) -> c_int;
    fn pam_authenticate(handle: *mut c_void, flags: c_int) -> c_int;
    fn pam_acct_mgmt(handle: *mut c_void, flags: c_int) -> c_int;
    fn pam_chauthtok(handle: *mut c_void, flags: c_int) -> c_int;
    fn pam_setcred(handle: *mut c_void, flags: c_int) -> c_int;
    fn pam_open_session(handle: *mut c_void, flags: c_int) -> c_int;
    fn pam_close_session(handle: *mut c_void, flags: c_int) -> c_int;
    fn pam_putenv(handle: *mut c_void, value: *const c_char) -> c_int;
    fn pam_getenvlist(handle: *mut c_void) -> *mut *mut c_char;
    fn pam_get_item(handle: *const c_void, kind: c_int, value: *mut *const c_void) -> c_int;
    fn pam_set_item(handle: *mut c_void, kind: c_int, value: *const c_void) -> c_int;
    fn pam_strerror(handle: *mut c_void, result: c_int) -> *const c_char;
    fn free(p: *mut c_void);
}
pub trait Api {
    unsafe fn start(
        &mut self,
        service: *const c_char,
        user: *const c_char,
        conv: *const Conversation,
        out: *mut *mut c_void,
    ) -> i32;
    unsafe fn call(&mut self, handle: *mut c_void, op: u32, flags: i32) -> i32;
    unsafe fn set_item(&mut self, _handle: *mut c_void, _kind: i32, _value: *const c_void) -> i32 {
        SYSTEM_ERR
    }
    unsafe fn put_env(&mut self, _handle: *mut c_void, _value: *const c_char) -> i32 {
        SYSTEM_ERR
    }
    fn error(&self, result: i32) -> String {
        format!("PAM error {result}")
    }
}
pub struct Native;
impl Api for Native {
    unsafe fn set_item(&mut self, handle: *mut c_void, kind: i32, value: *const c_void) -> i32 {
        pam_set_item(handle, kind, value)
    }
    unsafe fn put_env(&mut self, handle: *mut c_void, value: *const c_char) -> i32 {
        pam_putenv(handle, value)
    }
    fn error(&self, result: i32) -> String {
        unsafe {
            CStr::from_ptr(pam_strerror(ptr::null_mut(), result))
                .to_string_lossy()
                .into_owned()
        }
    }
    unsafe fn start(
        &mut self,
        s: *const c_char,
        u: *const c_char,
        c: *const Conversation,
        out: *mut *mut c_void,
    ) -> i32 {
        pam_start(s, u, c, out)
    }
    unsafe fn call(&mut self, h: *mut c_void, op: u32, flags: i32) -> i32 {
        match op {
            0 => pam_authenticate(h, flags),
            1 => pam_acct_mgmt(h, flags),
            2 => pam_chauthtok(h, flags),
            3 => pam_setcred(h, flags),
            4 => pam_open_session(h, flags),
            5 => pam_close_session(h, flags),
            6 => pam_end(h, flags),
            _ => SYSTEM_ERR,
        }
    }
}
pub struct Session<A: Api = Native> {
    api: A,
    handle: *mut c_void,
    conv: Conversation,
    result: i32,
    silent: i32,
    open: bool,
    end_attempted: bool,
    environment: Vec<CString>,
    login: login::State,
}
impl<A: Api> Session<A> {
    fn new(api: A, conv: Conversation) -> Self {
        Self {
            api,
            handle: ptr::null_mut(),
            conv,
            result: SUCCESS,
            silent: 0,
            open: false,
            end_attempted: false,
            environment: Vec::new(),
            login: login::State::default(),
        }
    }
    unsafe fn start(&mut self, service: *const c_char, user: *const c_char) -> bool {
        // A second start must not overwrite the only original handle, nor
        // silently end an established session. This wrapper owns one transaction.
        if !self.handle.is_null()
            || self.end_attempted
            || service.is_null()
            || self.conv.callback.is_none()
        {
            self.result = SYSTEM_ERR;
            return false;
        }
        self.result = self.api.start(service, user, &self.conv, &mut self.handle);
        if self.result == SUCCESS && self.handle.is_null() {
            self.result = SYSTEM_ERR;
        }
        self.result == SUCCESS
    }
    unsafe fn call(&mut self, op: u32, flags: i32) -> bool {
        if self.handle.is_null() || self.end_attempted || op > 6 {
            self.result = SYSTEM_ERR;
            return false;
        }
        if op == 6 {
            self.end_attempted = true;
        }
        self.result = self.api.call(self.handle, op, flags | self.silent);
        if op == 1 && self.result == NEW_AUTHTOK {
            return self.call(2, CHANGE_EXPIRED);
        }
        if self.result == SUCCESS {
            if op == 4 {
                self.open = true;
            }
            if op == 5 {
                self.open = false;
            }
            if op == 6 {
                self.handle = ptr::null_mut();
                self.open = false;
                self.environment.clear();
            }
        }
        self.result == SUCCESS
    }
}
impl<A: Api> Drop for Session<A> {
    fn drop(&mut self) {
        if !self.handle.is_null() && !self.end_attempted {
            // End exactly once. Failure may leave partially dismantled module
            // state; it is not permission to retry or claim successful cleanup.
            unsafe {
                if !self.call(6, 0) {
                    eprintln!("[PAM] end: {}", self.api.error(self.result));
                }
            }
        }
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_new(conv: *const Conversation) -> *mut Session {
    if conv.is_null() {
        return ptr::null_mut();
    }
    Box::into_raw(Box::new(Session::new(
        Native,
        Conversation {
            callback: (*conv).callback,
            data: (*conv).data,
        },
    )))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_free(p: *mut Session) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_start(
    p: &mut Session,
    s: *const c_char,
    u: *const c_char,
) -> bool {
    p.start(s, u)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_call(p: &mut Session, op: u32, flags: i32) -> bool {
    p.call(op, flags)
}
#[no_mangle]
pub extern "C" fn fllm_pam_open(p: &Session) -> bool {
    p.open
}
#[no_mangle]
pub extern "C" fn fllm_pam_silent(p: &mut Session, on: bool) {
    p.silent = if on { SILENT } else { 0 };
}
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_error(p: &Session) -> *const c_char {
    pam_strerror(ptr::null_mut(), p.result)
}
#[no_mangle]
pub extern "C" fn fllm_pam_result(p: &Session) -> i32 {
    p.result
}
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_item(p: &mut Session, kind: i32) -> *const c_void {
    if p.handle.is_null() || p.end_attempted {
        p.result = SYSTEM_ERR;
        return ptr::null();
    }
    let mut item = ptr::null();
    p.result = pam_get_item(p.handle, kind, &mut item);
    if p.result == SUCCESS {
        item
    } else {
        ptr::null()
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_set_item(
    p: &mut Session,
    kind: i32,
    item: *const c_void,
) -> bool {
    if p.handle.is_null() || p.end_attempted {
        p.result = SYSTEM_ERR;
        return false;
    }
    p.result = p.api.set_item(p.handle, kind, item);
    p.result == SUCCESS
}
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_putenv(p: &mut Session, value: *const c_char) -> bool {
    if p.handle.is_null() || p.end_attempted || value.is_null() {
        p.result = SYSTEM_ERR;
        return false;
    }
    p.result = p.api.put_env(p.handle, value);
    p.result == SUCCESS
}
struct Environment(*mut *mut c_char);
impl Drop for Environment {
    fn drop(&mut self) {
        unsafe {
            if self.0.is_null() {
                return;
            }
            let mut slot = self.0;
            while !(*slot).is_null() {
                free((*slot).cast());
                slot = slot.add(1);
            }
            free(self.0.cast());
        }
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_readenv(p: &mut Session) -> usize {
    p.environment.clear();
    if p.handle.is_null() || p.end_attempted {
        return 0;
    }
    let list = Environment(pam_getenvlist(p.handle));
    if list.0.is_null() {
        return 0;
    }
    let mut slot = list.0;
    while !(*slot).is_null() {
        p.environment.push(CStr::from_ptr(*slot).to_owned());
        slot = slot.add(1);
    }
    p.environment.len()
}
#[no_mangle]
pub extern "C" fn fllm_pam_env(p: &Session, index: usize) -> *const c_char {
    p.environment.get(index).map_or(ptr::null(), |s| s.as_ptr())
}
#[no_mangle]
pub extern "C" fn fllm_pam_clearenv(p: &mut Session) {
    p.environment.clear();
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::{cell::RefCell, collections::VecDeque, rc::Rc};
    #[derive(Default)]
    struct State {
        calls: Vec<(u32, i32)>,
        results: VecDeque<i32>,
        starts: usize,
    }
    struct Fake(Rc<RefCell<State>>);
    impl Api for Fake {
        unsafe fn start(
            &mut self,
            _: *const c_char,
            _: *const c_char,
            _: *const Conversation,
            out: *mut *mut c_void,
        ) -> i32 {
            self.0.borrow_mut().starts += 1;
            *out = std::ptr::NonNull::<u8>::dangling().as_ptr().cast();
            SUCCESS
        }
        unsafe fn call(&mut self, _: *mut c_void, op: u32, flags: i32) -> i32 {
            let mut s = self.0.borrow_mut();
            s.calls.push((op, flags));
            s.results.pop_front().unwrap_or(SUCCESS)
        }
    }
    unsafe extern "C" fn conversation(
        _: i32,
        _: *const *const c_void,
        _: *mut *mut c_void,
        _: *mut c_void,
    ) -> i32 {
        19
    }
    fn fixture() -> (Session<Fake>, Rc<RefCell<State>>) {
        let state = Rc::new(RefCell::new(State::default()));
        (
            Session::new(
                Fake(state.clone()),
                Conversation {
                    callback: Some(conversation),
                    data: ptr::null_mut(),
                },
            ),
            state,
        )
    }
    #[test]
    fn one_handle_and_explicit_end_prevent_duplicate_sessions() {
        unsafe {
            let (mut p, s) = fixture();
            assert!(!p.call(0, 0));
            assert!(s.borrow().calls.is_empty());
            assert!(p.start(c"fixture-only".as_ptr(), ptr::null()));
            assert!(!p.start(c"fixture-only".as_ptr(), ptr::null()));
            assert_eq!(s.borrow().starts, 1);
            assert!(p.call(4, 0));
            assert!(p.open);
            assert!(p.call(5, 0));
            assert!(!p.open);
            assert!(p.call(6, 0));
            drop(p);
            assert_eq!(s.borrow().calls, vec![(4, 0), (5, 0), (6, 0)]);
        }
    }
    #[test]
    fn failed_close_and_end_never_report_success_or_replace_handle() {
        unsafe {
            let (mut p, s) = fixture();
            p.start(c"fixture-only".as_ptr(), ptr::null());
            p.call(4, 0);
            s.borrow_mut().results.extend([SYSTEM_ERR, SYSTEM_ERR]);
            assert!(!p.call(5, 0));
            assert!(p.open);
            assert!(!p.call(6, 0));
            assert!(!p.handle.is_null());
            assert!(p.end_attempted);
            assert!(!p.start(c"fixture-only".as_ptr(), ptr::null()));
            assert!(!p.call(6, 0));
            assert!(!p.call(0, 0));
            assert_eq!(s.borrow().starts, 1);
            drop(p);
            assert_eq!(s.borrow().calls, vec![(4, 0), (5, 0), (6, 0)]);
        }
    }
    #[test]
    fn expired_password_uses_existing_handle_and_original_change_flags() {
        unsafe {
            let (mut p, s) = fixture();
            p.start(c"fixture-only".as_ptr(), ptr::null());
            p.silent = SILENT;
            s.borrow_mut().results.extend([NEW_AUTHTOK, SUCCESS]);
            assert!(p.call(1, 0));
            assert_eq!(
                s.borrow().calls,
                vec![(1, SILENT), (2, SILENT | CHANGE_EXPIRED)]
            );
            assert_eq!(s.borrow().starts, 1);
        }
    }
    #[test]
    fn failure_does_not_open_or_invoke_followup_operations() {
        unsafe {
            let (mut p, s) = fixture();
            p.start(c"fixture-only".as_ptr(), ptr::null());
            s.borrow_mut().results.push_back(SYSTEM_ERR);
            assert!(!p.call(4, 0));
            assert!(!p.open);
            assert_eq!(s.borrow().calls, vec![(4, 0)]);
        }
    }
}

#[cfg(test)]
mod private_system_pam {
    use super::*;
    use std::{
        fs,
        os::unix::fs::PermissionsExt,
        sync::atomic::{AtomicUsize, Ordering},
    };
    unsafe extern "C" {
        fn pam_start_confdir(
            service: *const c_char,
            user: *const c_char,
            conv: *const Conversation,
            directory: *const c_char,
            handle: *mut *mut c_void,
        ) -> c_int;
    }
    static NEXT: AtomicUsize = AtomicUsize::new(0);
    struct Fixture(std::path::PathBuf);
    impl Fixture {
        fn new(auth: &str) -> Self {
            let path = std::env::temp_dir().join(format!(
                "fllm-rust-pam-{}-{}",
                std::process::id(),
                NEXT.fetch_add(1, Ordering::Relaxed)
            ));
            fs::create_dir(&path).unwrap();
            fs::set_permissions(&path, fs::Permissions::from_mode(0o700)).unwrap();
            fs::write(path.join("fixture-only"),format!("auth required {auth}\naccount required pam_permit.so\npassword required pam_permit.so\nsession required pam_permit.so\n")).unwrap();
            Self(path)
        }
        unsafe fn start(&self) -> *mut Session {
            unsafe extern "C" fn refuse(
                _: i32,
                _: *const *const c_void,
                _: *mut *mut c_void,
                _: *mut c_void,
            ) -> i32 {
                19
            }
            let conv = Conversation {
                callback: Some(refuse),
                data: ptr::null_mut(),
            };
            let p = fllm_pam_new(&conv);
            let directory = CString::new(self.0.as_os_str().as_encoded_bytes()).unwrap();
            assert_eq!(
                pam_start_confdir(
                    c"fixture-only".as_ptr(),
                    c"fixture-only".as_ptr(),
                    &(*p).conv,
                    directory.as_ptr(),
                    &mut (*p).handle
                ),
                SUCCESS
            );
            p
        }
    }
    impl Drop for Fixture {
        fn drop(&mut self) {
            fs::remove_dir_all(&self.0).unwrap();
        }
    }
    #[test]
    #[ignore = "explicit private Linux PAM stack only; not installed login or credentials"]
    fn permit_lifecycle_and_environment_use_original_handle() {
        unsafe {
            let fixture = Fixture::new("pam_permit.so");
            let p = fixture.start();
            assert!(login::fllm_pam_login_authenticate(&mut *p));
            assert!(fllm_pam_set_item(
                &mut *p,
                3,
                c"fixture-tty".as_ptr().cast()
            ));
            assert_eq!(
                CStr::from_ptr(fllm_pam_item(&mut *p, 3).cast()).to_bytes(),
                b"fixture-tty"
            );
            assert!(fllm_pam_item(&mut *p, -1).is_null());
            assert_ne!(fllm_pam_result(&*p), SUCCESS);
            assert!(fllm_pam_putenv(
                &mut *p,
                c"FLLM_FIXTURE=dummy-only".as_ptr()
            ));
            let count = fllm_pam_readenv(&mut *p);
            assert_eq!(count, 1);
            assert_eq!(
                CStr::from_ptr(fllm_pam_env(&*p, 0)).to_bytes(),
                b"FLLM_FIXTURE=dummy-only"
            );
            fllm_pam_clearenv(&mut *p);
            assert!(fllm_pam_env(&*p, 0).is_null());
            assert!(login::fllm_pam_login_open(
                &mut *p,
                c"fixture-tty".as_ptr(),
                ptr::null(),
                ptr::null(),
                0
            ));
            assert!(fllm_pam_open(&*p));
            assert!(login::fllm_pam_login_cleanup(&mut *p));
            assert!(!fllm_pam_open(&*p));
            assert!(fllm_pam_call(&mut *p, 6, 0));
            assert!(!fllm_pam_call(&mut *p, 0, 0));
            fllm_pam_free(p);
        }
    }
    #[test]
    #[ignore = "explicit private Linux PAM stack only; not installed login or credentials"]
    fn denied_authentication_is_not_success_and_ends_original_handle() {
        unsafe {
            let fixture = Fixture::new("pam_deny.so");
            let p = fixture.start();
            assert!(!fllm_pam_call(&mut *p, 0, 0));
            assert!(!fllm_pam_open(&*p));
            assert!(!CStr::from_ptr(fllm_pam_error(&*p)).to_bytes().is_empty());
            assert!(fllm_pam_call(&mut *p, 6, 0));
            fllm_pam_free(p);
        }
    }
}
