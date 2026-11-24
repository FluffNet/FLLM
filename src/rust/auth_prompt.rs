// SPDX-FileCopyrightText: 2013 Martin Bříza <mbriza@redhat.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: LGPL-2.1-or-later
use crate::Text;
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Bytes {
    pub(crate) data: *const u8,
    pub(crate) len: usize,
}
impl Bytes {
    pub(crate) unsafe fn copy(self) -> Vec<u8> {
        if self.len == 0 {
            Vec::new()
        } else {
            std::slice::from_raw_parts(self.data, self.len).to_vec()
        }
    }
    pub(crate) fn view(s: &[u8]) -> Self {
        Self {
            data: s.as_ptr(),
            len: s.len(),
        }
    }
}
pub struct AuthPrompt {
    pub(crate) kind: i32,
    pub(crate) message: Vec<u16>,
    pub(crate) hidden: bool,
    pub(crate) response: Vec<u8>,
}
impl AuthPrompt {
    fn erase(&mut self) {
        for byte in &mut self.response {
            unsafe {
                std::ptr::write_volatile(byte, 0);
            }
        }
        std::sync::atomic::compiler_fence(std::sync::atomic::Ordering::SeqCst);
    }
    pub(crate) fn replace(&mut self, new: Vec<u8>) -> bool {
        if new == self.response {
            let mut copy = Self {
                kind: 0,
                message: Vec::new(),
                hidden: false,
                response: new,
            };
            copy.erase();
            return false;
        }
        self.erase();
        self.response = new;
        true
    }
}
impl Drop for AuthPrompt {
    fn drop(&mut self) {
        self.erase();
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_auth_prompt_new(
    kind: i32,
    message: Text,
    hidden: bool,
    response: Bytes,
) -> *mut AuthPrompt {
    Box::into_raw(Box::new(AuthPrompt {
        kind,
        message: message.copy(),
        hidden,
        response: response.copy(),
    }))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_auth_prompt_free(p: *mut AuthPrompt) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_auth_prompt_kind(p: &AuthPrompt) -> i32 {
    p.kind
}
#[no_mangle]
pub extern "C" fn fllm_auth_prompt_hidden(p: &AuthPrompt) -> bool {
    p.hidden
}
#[no_mangle]
pub extern "C" fn fllm_auth_prompt_message(p: &AuthPrompt) -> Text {
    Text::view(&p.message)
}
#[no_mangle]
pub extern "C" fn fllm_auth_prompt_response(p: &AuthPrompt) -> Bytes {
    Bytes::view(&p.response)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_auth_prompt_set_response(
    p: &mut AuthPrompt,
    response: Bytes,
) -> bool {
    p.replace(response.copy())
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn responses_are_owned_and_replaced_without_retained_history() {
        unsafe {
            let mut input = b"dummy".to_vec();
            let p = fllm_auth_prompt_new(129, Text::view(&[0x5e1]), true, Bytes::view(&input));
            input.fill(0);
            assert_eq!((*p).response, b"dummy");
            assert!(!fllm_auth_prompt_set_response(
                &mut *p,
                Bytes::view(b"dummy")
            ));
            for _ in 0..10000 {
                assert!(fllm_auth_prompt_set_response(
                    &mut *p,
                    Bytes::view(b"replacement")
                ));
                assert!(fllm_auth_prompt_set_response(
                    &mut *p,
                    Bytes::view(b"dummy")
                ));
            }
            (*p).erase();
            assert!((*p).response.iter().all(|b| *b == 0));
            fllm_auth_prompt_free(p);
        }
    }
}
