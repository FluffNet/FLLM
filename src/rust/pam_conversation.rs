// SPDX-FileCopyrightText: 2013 Martin Bříza <mbriza@redhat.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Original PAM conversation prompt prediction and response ownership. This
//! module neither authenticates nor stores responses beyond the original request.
use crate::{
    auth_prompt::{AuthPrompt, Bytes},
    Text,
};
const UNKNOWN: i32 = 1;
const CURRENT: i32 = 16;
const NEW: i32 = 17;
const REPEAT: i32 = 18;
const USER: i32 = 128;
const PASSWORD: i32 = 129;
fn prompt(kind: i32, message: Vec<u16>, hidden: bool) -> AuthPrompt {
    AuthPrompt {
        kind,
        message,
        hidden,
        response: Vec::new(),
    }
}
fn literal(kind: i32, message: &str, hidden: bool) -> AuthPrompt {
    prompt(kind, message.encode_utf16().collect(), hidden)
}
fn predicted(kind: i32) -> Option<Vec<AuthPrompt>> {
    match kind {
        USER => Some(vec![
            literal(USER, "login:", false),
            literal(PASSWORD, "Password: ", true),
        ]),
        CURRENT => Some(vec![
            literal(CURRENT, "(current) UNIX password: ", true),
            literal(NEW, "New password: ", true),
            literal(REPEAT, "Retype new password: ", true),
        ]),
        NEW => Some(vec![
            literal(NEW, "New password: ", true),
            literal(REPEAT, "Retype new password: ", true),
        ]),
        _ => None,
    }
}
fn word(c: u16) -> bool {
    c <= 127 && ((c as u8).is_ascii_alphanumeric() || c == b'_' as u16)
}
fn contains_word(message: &[u16], token: &str) -> bool {
    let token: Vec<u16> = token.encode_utf16().collect();
    message.windows(token.len()).enumerate().any(|(i, w)| {
        // Qt's default PCRE Unicode caseless matching includes the two
        // non-ASCII single-character folds to ASCII. Word boundaries still
        // use the original code units, not the folded keyword spelling.
        w.iter().zip(&token).all(|(c, t)| match *c {
            0x017f => *t == u16::from(b's'),
            0x212a => *t == u16::from(b'k'),
            _ => c == t,
        }) && (i == 0 || !word(message[i - 1]))
            && (i + w.len() == message.len() || !word(message[i + w.len()]))
    })
}
fn classify(style: i32, message: &[u16]) -> i32 {
    if style != 1 {
        return USER;
    }
    let lower: Vec<u16> = message
        .iter()
        .map(|c| {
            if *c <= 127 {
                (*c as u8).to_ascii_lowercase() as u16
            } else {
                *c
            }
        })
        .collect();
    if !contains_word(&lower, "password") {
        return UNKNOWN;
    }
    if [
        "reenter", "re-enter", "retype", "re-type", "again", "confirm", "repeat",
    ]
    .iter()
    .any(|t| contains_word(&lower, t))
    {
        REPEAT
    } else if contains_word(&lower, "new") {
        NEW
    } else if ["old", "current"].iter().any(|t| contains_word(&lower, t)) {
        CURRENT
    } else {
        PASSWORD
    }
}
#[repr(C)]
pub struct Reply {
    kind: i32,
    message: Text,
    hidden: bool,
    response: Bytes,
}
pub struct Conversation {
    prompts: Vec<AuthPrompt>,
    sent: bool,
    taken: AuthPrompt,
    batch_running: bool,
}
impl Conversation {
    fn new() -> Self {
        Self {
            prompts: Vec::new(),
            sent: false,
            taken: prompt(0, Vec::new(), false),
            batch_running: false,
        }
    }
    fn position(&self, kind: i32, message: &[u16]) -> Option<usize> {
        self.prompts.iter().position(|p| {
            if kind == UNKNOWN {
                p.message == message
            } else {
                p.kind == kind
            }
        })
    }
    fn insert(&mut self, style: i32, message: Vec<u16>, predict: bool) -> bool {
        let kind = classify(style, &message);
        if let Some(index) = self.position(kind, &message) {
            if self.sent {
                return false;
            }
            self.prompts[index].message = message;
            return true;
        }
        if self.sent && !self.prompts.is_empty() {
            self.prompts.clear();
            self.sent = false;
        }
        if let Some(next) = predict.then(|| predicted(kind)).flatten() {
            self.prompts = next;
        } else {
            self.prompts.push(prompt(kind, message, style == 1));
        }
        true
    }
}
#[no_mangle]
pub extern "C" fn fllm_pam_data_new() -> *mut Conversation {
    Box::into_raw(Box::new(Conversation::new()))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_data_free(p: *mut Conversation) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_data_insert(
    p: &mut Conversation,
    style: i32,
    message: Text,
    predict: bool,
) -> bool {
    p.insert(style, message.copy(), predict)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_data_info(
    p: &mut Conversation,
    message: Text,
    predict: bool,
) -> bool {
    let message = message.copy();
    let prefix: Vec<u16> = "Changing password for ".encode_utf16().collect();
    // Match the existing anchored expression, including its final-newline rule.
    let message = message.strip_suffix(&[10]).unwrap_or(&message);
    let change = message
        .strip_prefix(prefix.as_slice())
        .is_some_and(|name| !name.is_empty() && !name.contains(&32));
    if change && predict {
        p.prompts = predicted(CURRENT).unwrap();
    }
    change
}
#[no_mangle]
pub extern "C" fn fllm_pam_data_count(p: &Conversation) -> usize {
    if p.sent {
        0
    } else {
        p.prompts.len()
    }
}
#[no_mangle]
pub extern "C" fn fllm_pam_data_prompt(p: &Conversation, index: usize) -> *const AuthPrompt {
    if p.sent {
        std::ptr::null()
    } else {
        p.prompts.get(index).map_or(std::ptr::null(), |r| r)
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_data_complete(
    p: &mut Conversation,
    rows: *const Reply,
    count: usize,
) -> bool {
    if p.sent || count == 0 || count > 32 || count != p.prompts.len() || rows.is_null() {
        return false;
    }
    let rows = std::slice::from_raw_parts(rows, count);
    if !rows.iter().zip(&p.prompts).all(|(r, p)| {
        r.kind == p.kind
            && r.hidden == p.hidden
            && r.message.copy() == p.message
            && (r.response.len == 0 || !r.response.data.is_null())
    }) {
        return false;
    }
    for (r, p) in rows.iter().zip(&mut p.prompts) {
        p.replace(r.response.copy());
    }
    p.sent = true;
    true
}
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_data_take(
    p: &mut Conversation,
    style: i32,
    message: Text,
) -> Bytes {
    p.taken.replace(Vec::new());
    let message = message.copy();
    if let Some(index) = p.position(classify(style, &message), &message) {
        let mut row = p.prompts.remove(index);
        p.taken.replace(std::mem::take(&mut row.response));
    }
    if p.prompts.is_empty() {
        p.sent = false;
    }
    Bytes::view(&p.taken.response)
}
#[no_mangle]
pub extern "C" fn fllm_pam_data_clear_taken(p: &mut Conversation) {
    p.taken.replace(Vec::new());
}

#[repr(C)]
pub struct Message {
    pub style: i32,
    pub text: Text,
}
type RequestCallback = unsafe extern "C" fn(*mut std::ffi::c_void) -> bool;
type NoticeCallback = unsafe extern "C" fn(*mut std::ffi::c_void, Text, bool, i32);
struct Batch(*mut Conversation);
impl Drop for Batch {
    fn drop(&mut self) {
        unsafe {
            (*self.0).batch_running = false;
        }
    }
}
/// Qt supplies decoded local-encoding messages and the original request/notice
/// transport. No mutable reference crosses a callback into that transport.
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_batch(
    p: *mut Conversation,
    messages: *const Message,
    count: usize,
    context: *mut std::ffi::c_void,
    request: Option<RequestCallback>,
    notice: Option<NoticeCallback>,
    output: *mut *mut crate::pam_responses::PamResponse,
) -> i32 {
    if output.is_null() {
        return 19;
    }
    *output = std::ptr::null_mut();
    if p.is_null() || messages.is_null() || count == 0 || count > 32 || (*p).batch_running {
        return 19;
    }
    let (Some(request), Some(notice)) = (request, notice) else {
        return 19;
    };
    let messages = std::slice::from_raw_parts(messages, count);
    if messages
        .iter()
        .any(|m| !matches!(m.style, 1..=4) || (m.text.len > 0 && m.text.data.is_null()))
    {
        return 19;
    }
    (*p).batch_running = true;
    let _batch = Batch(p);
    let mut new_request = false;
    for m in messages {
        match m.style {
            1 | 2 => new_request |= fllm_pam_data_insert(&mut *p, m.style, m.text, count == 1),
            3 => notice(context, m.text, true, 2),
            4 => {
                let kind = if fllm_pam_data_info(&mut *p, m.text, count == 1) {
                    2
                } else {
                    1
                };
                notice(context, m.text, false, kind);
            }
            _ => unreachable!(),
        }
    }
    if new_request && fllm_pam_data_count(&*p) > 0 && (!request(context) || !(*p).sent) {
        (*p).prompts.clear();
        (*p).taken.replace(Vec::new());
        (*p).sent = false;
        return 19;
    }
    // Each temporary response owns its erasure. The successfully packed libc
    // array transfers to Linux-PAM; no Qt password-copy list is needed here.
    let mut values = Vec::with_capacity(count);
    for m in messages {
        let mut value = prompt(0, Vec::new(), false);
        if matches!(m.style, 1 | 2) {
            let bytes = fllm_pam_data_take(&mut *p, m.style, m.text);
            value.replace(bytes.copy());
            fllm_pam_data_clear_taken(&mut *p);
        }
        values.push(value);
    }
    let replies: Vec<_> = values
        .iter()
        .zip(messages)
        .map(|(v, m)| crate::pam_responses::ReplyInput {
            data: v.response.as_ptr(),
            len: v.response.len(),
            style: m.style,
        })
        .collect();
    crate::pam_responses::fllm_pam_responses(replies.as_ptr(), replies.len(), output)
}
#[cfg(test)]
mod tests {
    use super::*;
    fn text(s: &str) -> Vec<u16> {
        s.encode_utf16().collect()
    }
    #[test]
    fn predicted_login_preserves_password_until_original_followup() {
        unsafe {
            let mut p = Conversation::new();
            assert!(p.insert(2, text("login:"), true));
            assert_eq!(p.prompts.len(), 2);
            let user = text("login:");
            let pass = text("Password: ");
            let rows = [
                Reply {
                    kind: USER,
                    message: Text::view(&user),
                    hidden: false,
                    response: Bytes::view(b"fixture"),
                },
                Reply {
                    kind: PASSWORD,
                    message: Text::view(&pass),
                    hidden: true,
                    response: Bytes::view(b"dummy-only"),
                },
            ];
            assert!(fllm_pam_data_complete(&mut p, rows.as_ptr(), 2));
            assert!(!fllm_pam_data_complete(&mut p, rows.as_ptr(), 2));
            fllm_pam_data_take(&mut p, 2, Text::view(&user));
            assert_eq!(p.taken.response, b"fixture");
            assert!(!p.insert(1, text("Password:"), true));
            fllm_pam_data_take(&mut p, 1, Text::view(&pass));
            assert_eq!(p.taken.response, b"dummy-only");
            assert!(!p.sent);
            assert!(p.prompts.is_empty());
            fllm_pam_data_clear_taken(&mut p);
            assert!(p.taken.response.is_empty());
        }
    }
    #[test]
    fn password_change_and_unknown_prompts_keep_distinct_original_answers() {
        for (s, kind) in [
            ("Retype new password: ", REPEAT),
            ("re-enter PASSWORD", REPEAT),
            ("new password", NEW),
            ("current password", CURRENT),
            ("old password", CURRENT),
            ("Password:", PASSWORD),
            ("passwordless", UNKNOWN),
            ("new_password", UNKNOWN),
        ] {
            assert_eq!(classify(1, &text(s)), kind);
        }
        unsafe {
            let mut p = Conversation::new();
            assert!(fllm_pam_data_info(
                &mut p,
                Text::view(&text("Changing password for fixture")),
                true
            ));
            assert_eq!(
                p.prompts.iter().map(|p| p.kind).collect::<Vec<_>>(),
                [CURRENT, NEW, REPEAT]
            );
            p.prompts.clear();
            assert!(p.insert(1, text("One-time token:"), false));
            assert!(p.insert(1, text("Other token:"), false));
            let a = text("One-time token:");
            let b = text("Other token:");
            let mut rows = [
                Reply {
                    kind: UNKNOWN,
                    message: Text::view(&a),
                    hidden: true,
                    response: Bytes::view(b"first"),
                },
                Reply {
                    kind: UNKNOWN,
                    message: Text::view(&b),
                    hidden: true,
                    response: Bytes::view(b"second"),
                },
            ];
            rows[1].hidden = false;
            assert!(!fllm_pam_data_complete(&mut p, rows.as_ptr(), 2));
            assert!(p.prompts.iter().all(|p| p.response.is_empty()));
            rows[1].hidden = true;
            assert!(fllm_pam_data_complete(&mut p, rows.as_ptr(), 2));
            fllm_pam_data_take(&mut p, 1, Text::view(&b));
            assert_eq!(p.taken.response, b"second");
            fllm_pam_data_take(&mut p, 1, Text::view(&a));
            assert_eq!(p.taken.response, b"first");
        }
    }
    #[test]
    fn unconsumed_prediction_is_retired_by_new_prompt() {
        let mut p = Conversation::new();
        p.insert(2, text("login:"), true);
        p.sent = true;
        p.prompts[1].replace(b"dummy-only".to_vec());
        assert!(p.insert(1, text("Token:"), false));
        assert!(!p.sent);
        assert_eq!(p.prompts.len(), 1);
        assert_eq!(p.prompts[0].kind, UNKNOWN);
        assert!(p.prompts[0].response.is_empty());
    }
}
