// SPDX-FileCopyrightText: 2014 Martin Bříza <mbriza@redhat.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Existing local helper framing: native-endian signed 64-bit length, followed
//! by the unchanged Qt payload. No partial header is interpreted as a length.
use crate::auth_prompt::Bytes;
const LIMIT: usize = 16 * 1024 * 1024;
#[derive(Default)]
pub struct Frame {
    header: [u8; 8],
    header_used: usize,
    length: Option<usize>,
    body: Vec<u8>,
    failed: bool,
}
impl Frame {
    fn need(&self) -> usize {
        if self.failed {
            0
        } else {
            self.length
                .map_or(8 - self.header_used, |length| length - self.body.len())
        }
    }
    fn feed(&mut self, bytes: &[u8]) -> bool {
        if self.failed || bytes.is_empty() || bytes.len() > self.need() {
            self.failed = true;
            return false;
        }
        if self.length.is_none() {
            self.header[self.header_used..self.header_used + bytes.len()].copy_from_slice(bytes);
            self.header_used += bytes.len();
            if self.header_used == 8 {
                let length = i64::from_ne_bytes(self.header);
                if length < 0 || length as u64 > LIMIT as u64 {
                    self.failed = true;
                    return false;
                }
                self.length = Some(length as usize);
            }
        } else {
            self.body.extend_from_slice(bytes);
        }
        true
    }
}
impl Drop for Frame {
    fn drop(&mut self) {
        for byte in &mut self.body {
            unsafe {
                std::ptr::write_volatile(byte, 0);
            }
        }
        std::sync::atomic::compiler_fence(std::sync::atomic::Ordering::SeqCst);
    }
}
#[no_mangle]
pub extern "C" fn fllm_auth_frame_new() -> *mut Frame {
    Box::into_raw(Box::default())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_auth_frame_free(p: *mut Frame) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_auth_frame_need(p: &Frame) -> usize {
    p.need()
}
#[no_mangle]
pub unsafe extern "C" fn fllm_auth_frame_feed(p: &mut Frame, bytes: Bytes) -> bool {
    if bytes.len != 0 && bytes.data.is_null() {
        p.failed = true;
        return false;
    }
    p.feed(if bytes.len == 0 {
        &[]
    } else {
        std::slice::from_raw_parts(bytes.data, bytes.len)
    })
}
#[no_mangle]
pub extern "C" fn fllm_auth_frame_done(p: &Frame) -> bool {
    !p.failed && p.length.is_some_and(|n| p.body.len() == n)
}
#[no_mangle]
pub extern "C" fn fllm_auth_frame_data(p: &Frame) -> Bytes {
    Bytes::view(if fllm_auth_frame_done(p) {
        &p.body
    } else {
        &[]
    })
}
#[no_mangle]
pub unsafe extern "C" fn fllm_auth_frame_header(length: usize, out: *mut u8) -> bool {
    if length > LIMIT || out.is_null() {
        return false;
    }
    std::ptr::copy_nonoverlapping((length as i64).to_ne_bytes().as_ptr(), out, 8);
    true
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn partial_header_and_body_never_publish_incomplete_payload() {
        let body = b"dummy only";
        let header = (body.len() as i64).to_ne_bytes();
        let mut p = Frame::default();
        for b in header {
            assert!(!fllm_auth_frame_done(&p));
            assert!(p.feed(&[b]));
        }
        for b in body {
            assert!(!fllm_auth_frame_done(&p));
            assert!(p.feed(&[*b]));
        }
        assert!(fllm_auth_frame_done(&p));
        assert_eq!(p.body, body);
        assert!(!p.feed(b"extra"));
        assert!(!fllm_auth_frame_done(&p));
    }
    #[test]
    fn malformed_and_oversized_lengths_retire_without_allocation() {
        for length in [-1, i64::MAX, LIMIT as i64 + 1] {
            let mut p = Frame::default();
            assert!(!p.feed(&length.to_ne_bytes()));
            assert_eq!(p.body.capacity(), 0);
            assert_eq!(p.need(), 0);
            assert!(!p.feed(&0i64.to_ne_bytes()));
        }
        let mut p = Frame::default();
        assert!(p.feed(&0i64.to_ne_bytes()));
        assert!(fllm_auth_frame_done(&p));
        let mut p = Frame::default();
        assert!(p.feed(&(LIMIT as i64).to_ne_bytes()));
        assert_eq!(p.need(), LIMIT);
    }
    #[test]
    fn encoding_preserves_original_native_endian_wire() {
        unsafe {
            let mut bytes = [0; 8];
            assert!(fllm_auth_frame_header(1234, bytes.as_mut_ptr()));
            assert_eq!(bytes, 1234i64.to_ne_bytes());
            assert!(!fllm_auth_frame_header(LIMIT + 1, bytes.as_mut_ptr()));
            assert_eq!(bytes, 1234i64.to_ne_bytes());
        }
    }
}
