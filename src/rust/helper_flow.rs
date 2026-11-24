// SPDX-FileCopyrightText: 2013 Martin Bříza <mbriza@redhat.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Original helper startup policy. The Qt adapter retains the original socket,
//! PAM wrapper and QProcess. No failed reply may authorize opening a session.
use crate::Text;
use std::{ffi::c_void, ptr};
#[repr(u32)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Step {
    Hello = 1,
    Start,
    Authenticate,
    CanonicalUser,
    AuthenticationReply,
    Open,
    OpenedReply,
    AuthenticationFailed,
    OpeningFailed,
}
pub struct Helper {
    socket: Vec<u16>,
    user: Vec<u16>,
    command: Vec<u16>,
    id: i64,
    greeter: bool,
    automatic: bool,
    begun: bool,
}
impl Helper {
    fn parse(args: &[Vec<u16>]) -> Option<Self> {
        fn value(args: &[Vec<u16>], flag: &str) -> Option<Vec<u16>> {
            let flag: Vec<u16> = flag.encode_utf16().collect();
            match args.iter().position(|a| *a == flag) {
                Some(i) => args.get(i + 1).cloned(),
                None => Some(Vec::new()),
            }
        }
        let socket = value(args, "--socket")?;
        let id = String::from_utf16(&value(args, "--id")?)
            .ok()?
            .trim()
            .parse::<i64>()
            .ok()?;
        if socket.is_empty() || id <= 0 {
            return None;
        }
        let command = value(args, "--start")?;
        let user = value(args, "--user")?;
        value(args, "--display-server")?; // Original accepted but unused option.
        let has = |flag: &str| {
            args.iter()
                .any(|arg| arg.iter().copied().eq(flag.encode_utf16()))
        };
        Some(Self {
            socket,
            user,
            command,
            id,
            greeter: has("--greeter"),
            automatic: has("--autologin"),
            begun: false,
        })
    }
}
fn execute(root: bool, session: bool, mut call: impl FnMut(Step) -> bool) -> i32 {
    if !root || !call(Step::Hello) {
        return 3;
    }
    if !call(Step::Start) || !call(Step::Authenticate) || !call(Step::CanonicalUser) {
        call(Step::AuthenticationFailed);
        return 1;
    }
    if !call(Step::AuthenticationReply) {
        return 3;
    }
    if !session {
        return 0;
    }
    if !call(Step::Open) {
        call(Step::OpeningFailed);
        return 2;
    }
    if !call(Step::OpenedReply) {
        return 3;
    }
    -1 // Keep the original session/helper event loop alive.
}
#[no_mangle]
pub unsafe extern "C" fn fllm_helper_new(args: *const Text, count: usize) -> *mut Helper {
    if count == 0 || args.is_null() {
        return ptr::null_mut();
    }
    let values: Vec<_> = std::slice::from_raw_parts(args, count)
        .iter()
        .map(|arg| arg.copy())
        .collect();
    Helper::parse(&values).map_or(ptr::null_mut(), |h| Box::into_raw(Box::new(h)))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_helper_free(p: *mut Helper) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_helper_text(p: &Helper, field: u32) -> Text {
    Text::view(match field {
        0 => &p.socket,
        1 => &p.user,
        2 => &p.command,
        _ => &[],
    })
}
#[no_mangle]
pub extern "C" fn fllm_helper_value(p: &Helper, field: u32) -> i64 {
    match field {
        0 => p.id,
        1 => i64::from(p.greeter),
        2 => i64::from(p.automatic),
        _ => 0,
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_helper_execute(
    p: *mut Helper,
    context: *mut c_void,
    root: bool,
    callback: unsafe extern "C" fn(*mut c_void, u32) -> bool,
) -> i32 {
    if p.is_null() || (*p).begun {
        return 3;
    }
    (*p).begun = true;
    let session = !(*p).command.is_empty();
    // No Rust borrow survives the callback: Qt may query this original setup.
    execute(root, session, |step| callback(context, step as u32))
}
#[no_mangle]
pub extern "C" fn fllm_helper_reply(
    expected: i32,
    actual: i32,
    valid: bool,
    complete: bool,
) -> bool {
    valid && complete && expected == actual && (4..=7).contains(&expected)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_helper_environment_key(value: Text) -> i64 {
    let value = value.copy();
    if value.contains(&0) {
        return -1;
    }
    match value.iter().position(|c| *c == b'=' as u16) {
        Some(position) if position > 0 => i64::try_from(position).unwrap_or(-1),
        _ => -1,
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn preserves_original_selectors_and_rejects_missing_identity() {
        let args = |v: &[&str]| {
            v.iter()
                .map(|s| s.encode_utf16().collect())
                .collect::<Vec<_>>()
        };
        let h = Helper::parse(&args(&[
            "helper",
            "--socket",
            "private",
            "--id",
            " +42 ",
            "--user",
            "שלום",
            "--start",
            "original",
            "--greeter",
            "--autologin",
        ]))
        .unwrap();
        assert_eq!(h.id, 42);
        assert!(h.greeter && h.automatic);
        assert_eq!(String::from_utf16(&h.user).unwrap(), "שלום");
        for values in [
            vec!["--socket", "private"],
            vec!["--socket", "private", "--id", "0"],
            vec!["--socket", "private", "--id", "-1"],
            vec!["--socket", "private", "--id", "9223372036854775808"],
            vec!["--socket", "private", "--id", "1", "--start"],
        ] {
            assert!(Helper::parse(&args(&values)).is_none());
        }
    }
    #[test]
    fn no_open_after_failed_original_authentication_or_reply() {
        for failure in [
            Step::Hello,
            Step::Start,
            Step::Authenticate,
            Step::CanonicalUser,
            Step::AuthenticationReply,
        ] {
            let mut calls = Vec::new();
            let code = execute(true, true, |step| {
                calls.push(step);
                step != failure
            });
            assert!(code > 0);
            assert!(!calls.contains(&Step::Open));
            assert_eq!(
                calls.iter().filter(|s| **s == Step::Authenticate).count(),
                if [Step::Hello, Step::Start].contains(&failure) {
                    0
                } else {
                    1
                }
            );
        }
        let mut called = false;
        assert_eq!(
            execute(false, true, |_| {
                called = true;
                true
            }),
            3
        );
        assert!(!called);
    }
    #[test]
    fn auth_only_does_not_open_and_original_success_is_not_repeated() {
        for session in [false, true] {
            let mut calls = Vec::new();
            assert_eq!(
                execute(true, session, |step| {
                    calls.push(step);
                    true
                }),
                if session { -1 } else { 0 }
            );
            assert_eq!(
                calls.iter().filter(|s| **s == Step::Authenticate).count(),
                1
            );
            assert_eq!(calls.contains(&Step::Open), session);
        }
        let mut calls = Vec::new();
        assert_eq!(
            execute(true, true, |step| {
                calls.push(step);
                step != Step::Open
            }),
            2
        );
        assert_eq!(calls.last(), Some(&Step::OpeningFailed));
        assert_eq!(execute(true, true, |step| step != Step::OpenedReply), 3);
    }
    #[test]
    fn original_helper_execution_is_consumed_once_even_after_failure() {
        unsafe extern "C" fn callback(context: *mut c_void, _: u32) -> bool {
            *(context as *mut usize) += 1;
            true
        }
        for root in [false, true] {
            let args: Vec<_> = ["helper", "--socket", "original", "--id", "1"]
                .iter()
                .map(|s| s.encode_utf16().collect())
                .collect();
            let mut helper = Helper::parse(&args).unwrap();
            let mut count = 0usize;
            let result = unsafe {
                fllm_helper_execute(
                    &mut helper,
                    (&mut count as *mut usize).cast(),
                    root,
                    callback,
                )
            };
            assert_eq!(result, if root { 0 } else { 3 });
            let first = count;
            assert_eq!(
                unsafe {
                    fllm_helper_execute(
                        &mut helper,
                        (&mut count as *mut usize).cast(),
                        true,
                        callback,
                    )
                },
                3
            );
            assert_eq!(count, first);
        }
    }
    #[test]
    fn malformed_partial_trailing_or_wrong_reply_cannot_authorize_progress() {
        for expected in 4..=7 {
            for actual in 0..9 {
                for valid in [false, true] {
                    for complete in [false, true] {
                        assert_eq!(
                            fllm_helper_reply(expected, actual, valid, complete),
                            valid && complete && expected == actual
                        );
                    }
                }
            }
        }
    }
}
