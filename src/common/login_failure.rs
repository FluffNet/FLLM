mod greeter_lifecycle;
mod session_reuse;
mod display_state;
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
use std::{
    collections::HashMap,
    ffi::{c_char, CStr},
    sync::{LazyLock, Mutex},
};
const LIMIT: usize = 8192;

// Called only after both normal session lookups found no desktop file.
// This suppresses the obsolete first-boot configuration warning, not failures
// of an installed setup session or another user's automatic login.
#[no_mangle]
pub unsafe extern "C" fn fllm_expected_missing_autologin(
    user: *const c_char,
    session: *const c_char,
) -> bool {
    if user.is_null() || session.is_null() {
        return false;
    }
    CStr::from_ptr(user).to_bytes() == b"fluffsetup"
        && matches!(
            CStr::from_ptr(session).to_bytes(),
            b"fluffsetup" | b"fluffsetup.desktop"
        )
}

#[cfg(test)]
mod autologin_tests {
    use super::*;
    use std::ffi::CString;

    #[test]
    fn suppresses_only_exact_temporary_account_and_session() {
        for (user, session, expected) in [
            ("fluffsetup", "fluffsetup.desktop", true),
            ("fluffsetup", "fluffsetup", true),
            ("alice", "fluffsetup.desktop", false),
            ("fluffsetup", "plasma.desktop", false),
            ("", "fluffsetup.desktop", false),
            ("fluffsetup", "", false),
            ("FluffSetup", "fluffsetup.desktop", false),
            ("fluffsetup", "/tmp/fluffsetup.desktop", false),
            ("fluffsetup", "fluffsetup.desktop.bak", false),
            ("fluffsetup", " fluffsetup.desktop", false),
        ] {
            let u = CString::new(user).unwrap();
            let s = CString::new(session).unwrap();
            assert_eq!(
                unsafe { fllm_expected_missing_autologin(u.as_ptr(), s.as_ptr()) },
                expected
            );
        }
        assert!(!unsafe { fllm_expected_missing_autologin(std::ptr::null(), std::ptr::null()) });
    }
}
#[derive(Default)]
struct Report {
    text: String,
    secret: String,
    failed: bool,
    truncated: bool,
}
impl Report {
    fn append(&mut self, input: &str) {
        let input = if self.secret.is_empty() {
            input.to_owned()
        } else {
            input.replace(&self.secret, "[redacted]")
        };
        // Plain text only: discard terminal escape sequences and control/bidi controls.
        let mut escape = false;
        for c in input.chars() {
            if c == '\u{1b}' {
                escape = true;
                continue;
            }
            if escape {
                if c.is_ascii_alphabetic() {
                    escape = false;
                }
                continue;
            }
            if (c.is_control() && c != '\n' && c != '\t')
                || matches!(c, '\u{202a}'..='\u{202e}' | '\u{2066}'..='\u{2069}')
            {
                continue;
            }
            if self.text.len() + c.len_utf8() > LIMIT {
                let mut remove = 2048;
                while !self.text.is_char_boundary(remove) {
                    remove += 1;
                }
                self.text.drain(..remove);
                self.truncated = true;
            }
            self.text.push(c);
        }
        if self.text.len() < LIMIT {
            self.text.push('\n');
        }
    }
    #[cfg(test)]
    fn finish(&mut self, code: i32) {
        self.finish_from(code, false);
    }
    fn finish_from(&mut self, code: i32, session: bool) {
        if code != 0 {
            if self.text.is_empty() {
                self.append("No additional error output was supplied.");
            }
            let explanation = if session {
                if code == -1 {
                    "The desktop session process crashed or was terminated by a signal."
                } else {
                    "The desktop startup program stopped with an error. This program-specific exit code has no verified FLLM meaning; its original output is shown below."
                }
            } else {
                match code {
                    1 => "Authentication or account validation failed. Check the authentication error below before trying again.",
                    2 => "Your desktop session could not be opened or ended unsuccessfully. The original startup error is shown below.",
                    3 => "The login helper could not complete its work because of an internal or system error.",
                    4 => "The login helper could not take control of the virtual terminal needed for your desktop.",
                    _ => "The login helper stopped unexpectedly with an unrecognized exit code. The available original error details are shown below.",
                }
            };
            let component = if session {
                "Desktop process"
            } else {
                "FLLM helper"
            };
            let summary = format!(
                "{explanation}\n\n{component} exit code: {code}\n{}",
                if self.truncated {
                    "[Earlier output omitted]\n"
                } else {
                    ""
                }
            );
            let remaining = LIMIT - summary.len();
            while self.text.len() > remaining {
                self.text.pop();
            }
            self.text.insert_str(0, &summary);
            self.failed = true;
        }
        // Authentication responses are never kept in a completed report.
        self.secret.clear();
    }
}
static REPORTS: LazyLock<Mutex<HashMap<String, Report>>> =
    LazyLock::new(|| Mutex::new(HashMap::new()));
unsafe fn string(p: *const c_char) -> String {
    if p.is_null() {
        return String::new();
    }
    CStr::from_ptr(p).to_string_lossy().into_owned()
}
// Operations: begin, append, fail, finish, read, acknowledge exact report.
// Buffers and keys are supplied by the trusted Qt transport adapter, never paths.
#[no_mangle]
pub unsafe extern "C" fn fllm_failure(
    op: u32,
    key: *const c_char,
    value: *const c_char,
    code: i32,
    out: *mut u8,
    cap: usize,
) -> usize {
    let key = string(key);
    let value = string(value);
    let Ok(mut reports) = REPORTS.lock() else {
        return 0;
    };
    if !reports.contains_key(&key) && reports.len() >= 16 {
        return 0;
    }
    let report = reports.entry(key).or_default();
    match op {
        0 => {
            *report = Report {
                secret: value,
                ..Report::default()
            }
        }
        1 => report.append(&value),
        2 => {
            report.append(&value);
            report.failed = true;
        }
        3 => report.finish_from(code, value == "session"),
        5 if report.text == value => *report = Report::default(),
        _ => (),
    }
    if op == 4 && report.failed && !out.is_null() && cap > 0 {
        let bytes = report.text.as_bytes();
        let mut len = bytes.len().min(cap - 1);
        while !report.text.is_char_boundary(len) {
            len -= 1;
        }
        std::ptr::copy_nonoverlapping(bytes.as_ptr(), out, len);
        *out.add(len) = 0;
        return len;
    }
    0
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn exit_64_and_success() {
        let mut r = Report::default();
        r.finish(64);
        assert!(r.failed);
        assert!(r.text.contains("64"));
        let mut r = Report::default();
        r.finish(0);
        assert!(!r.failed);
    }
    #[test]
    fn error_survives_successful_cleanup() {
        let mut r = Report::default();
        r.failed = true;
        r.append("permission denied");
        r.finish(0);
        assert!(r.failed);
        assert!(r.text.contains("permission denied"));
    }
    #[test]
    fn redact_and_bound() {
        let mut r = Report {
            secret: "private-password".into(),
            ..Default::default()
        };
        r.append("\x1b[31mprivate-password\x1b[0m\u{202e}");
        assert_eq!(r.text, "[redacted]\n");
        r.append(&"é".repeat(10000));
        assert!(r.text.len() <= LIMIT);
    }
    #[test]
    fn fresh_attempt_clears_report() {
        let mut r = Report::default();
        r.finish(64);
        r = Report::default();
        assert!(!r.failed);
        assert!(r.text.is_empty());
    }
    unsafe fn api(op: u32, key: &str, value: &str, code: i32) -> String {
        let key = std::ffi::CString::new(key).unwrap();
        let value = std::ffi::CString::new(value).unwrap();
        let mut out = [0u8; 8193];
        let n = fllm_failure(
            op,
            key.as_ptr(),
            value.as_ptr(),
            code,
            out.as_mut_ptr(),
            out.len(),
        );
        String::from_utf8(out[..n].to_vec()).unwrap()
    }
    #[test]
    fn restart_delivery_and_exact_ack() {
        unsafe {
            api(0, "seat-test", "secret", 0);
            api(2, "seat-test", "exec failed: secret", 0);
            api(3, "seat-test", "", 64);
            let first = api(4, "seat-test", "", 0);
            assert!(first.contains("exec failed: [redacted]"));
            assert_eq!(api(4, "seat-test", "", 0), first); // replacement greeter
            api(5, "seat-test", "stale acknowledgement", 0);
            assert_eq!(api(4, "seat-test", "", 0), first);
            assert!(api(4, "other-seat", "", 0).is_empty());
            api(5, "seat-test", &first, 0);
            assert!(api(4, "seat-test", "", 0).is_empty());
        }
    }
    #[test]
    fn all_failure_codes_and_bounded_exit_summary() {
        for code in [1, 2, 3, 4, 64, 127, -1] {
            let mut r = Report::default();
            r.append(&"x".repeat(9000));
            r.finish(code);
            assert!(r.failed);
            assert!(r.text.contains(&format!("exit code: {code}")));
            assert!(r.text.len() <= LIMIT);
        }
    }

    #[test]
    fn real_process_failure_output() {
        let output = std::process::Command::new("sh")
            .args(["-c", "printf 'fixture permission denied\\n' >&2; exit 64"])
            .output()
            .unwrap();
        let mut r = Report::default();
        r.append(&String::from_utf8_lossy(&output.stderr));
        r.finish(output.status.code().unwrap());
        assert!(r.failed && r.text.contains("fixture permission denied") && r.text.contains("64"));
    }

    #[test]
    fn helper_codes_have_distinct_explanations() {
        for (code, phrase) in [
            (1, "Authentication or account"),
            (2, "desktop session"),
            (3, "internal or system"),
            (4, "virtual terminal"),
            (64, "unrecognized exit code"),
        ] {
            let mut r = Report::default();
            r.finish(code);
            assert!(r.text.contains(phrase));
        }
        let mut r = Report::default();
        r.finish_from(1, true);
        assert!(!r
            .text
            .contains("Authentication or account validation failed"));
        assert!(r.text.contains("program-specific"));
    }
}
