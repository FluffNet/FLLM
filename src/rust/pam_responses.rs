// SPDX-FileCopyrightText: 2013 Martin Bříza <mbriza@redhat.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Linux-PAM owns the returned contiguous response array and frees it with
//! libc free. Before transfer, every partial allocation is owned by this guard.
use std::ffi::{c_char, c_void};
use std::ptr;
#[repr(C)]
pub struct ReplyInput {
    pub(crate) data: *const u8,
    pub(crate) len: usize,
    pub(crate) style: i32,
}
#[repr(C)]
pub struct PamResponse {
    response: *mut c_char,
    return_code: i32,
}
unsafe extern "C" {
    fn calloc(n: usize, size: usize) -> *mut c_void;
    fn free(p: *mut c_void);
}
trait Allocator {
    unsafe fn allocate(&mut self, bytes: usize) -> *mut c_void;
    unsafe fn release(&mut self, p: *mut c_void, bytes: usize);
}
struct Native;
impl Allocator for Native {
    unsafe fn allocate(&mut self, bytes: usize) -> *mut c_void {
        calloc(1, bytes)
    }
    unsafe fn release(&mut self, p: *mut c_void, _bytes: usize) {
        free(p)
    }
}
unsafe fn erase(p: *mut u8, len: usize) {
    for n in 0..len {
        ptr::write_volatile(p.add(n), 0);
    }
    std::sync::atomic::compiler_fence(std::sync::atomic::Ordering::SeqCst);
}
struct Replies<'a, A: Allocator> {
    data: *mut PamResponse,
    lengths: [usize; 32],
    count: usize,
    allocator: &'a mut A,
    transferred: bool,
}
impl<A: Allocator> Drop for Replies<'_, A> {
    fn drop(&mut self) {
        if self.transferred {
            return;
        }
        unsafe {
            for i in 0..self.count {
                let response = (*self.data.add(i)).response;
                if !response.is_null() {
                    erase(response.cast(), self.lengths[i]);
                    self.allocator.release(response.cast(), self.lengths[i]);
                }
            }
            self.allocator.release(
                self.data.cast(),
                self.count * std::mem::size_of::<PamResponse>(),
            );
        }
    }
}
unsafe fn pack<A: Allocator>(
    input: &[ReplyInput],
    allocator: &mut A,
) -> Result<*mut PamResponse, i32> {
    if input.is_empty() || input.len() > 32 {
        return Err(19);
    }
    for r in input {
        if !matches!(r.style, 1..=4) || r.len == usize::MAX || (r.len > 0 && r.data.is_null()) {
            return Err(19);
        }
        if r.len > 0 && std::slice::from_raw_parts(r.data, r.len).contains(&0) {
            return Err(19);
        }
    }
    let data = allocator
        .allocate(std::mem::size_of::<PamResponse>() * input.len())
        .cast::<PamResponse>();
    if data.is_null() {
        return Err(5);
    }
    let mut replies = Replies {
        data,
        lengths: [0; 32],
        count: input.len(),
        allocator,
        transferred: false,
    };
    for (i, r) in input.iter().enumerate() {
        if matches!(r.style, 3 | 4) {
            continue;
        }
        let bytes = r.len + 1;
        let response = replies.allocator.allocate(bytes).cast::<u8>();
        if response.is_null() {
            return Err(5);
        }
        replies.lengths[i] = bytes;
        (*data.add(i)).response = response.cast();
        if r.len > 0 {
            ptr::copy_nonoverlapping(r.data, response, r.len);
        }
    }
    replies.transferred = true;
    Ok(data)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_pam_responses(
    input: *const ReplyInput,
    count: usize,
    output: *mut *mut PamResponse,
) -> i32 {
    if output.is_null() {
        return 19;
    }
    *output = ptr::null_mut();
    if input.is_null() || count == 0 || count > 32 {
        return 19;
    }
    match pack(std::slice::from_raw_parts(input, count), &mut Native) {
        Ok(data) => {
            *output = data;
            0
        }
        Err(code) => code,
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    fn reply(text: &[u8], style: i32) -> ReplyInput {
        ReplyInput {
            data: text.as_ptr(),
            len: text.len(),
            style,
        }
    }
    #[test]
    fn multiple_responses_are_contiguous_and_null_terminated() {
        unsafe {
            let input = [
                reply(b"alice", 2),
                reply(b"dummy-only", 1),
                reply(b"", 4),
                reply(b"", 3),
            ];
            let mut p = ptr::null_mut();
            assert_eq!(fllm_pam_responses(input.as_ptr(), input.len(), &mut p), 0);
            for (i, expected) in [b"alice".as_slice(), b"dummy-only"].iter().enumerate() {
                assert_eq!(
                    std::ffi::CStr::from_ptr((*p.add(i)).response).to_bytes(),
                    *expected
                );
                assert_eq!((*p.add(i)).return_code, 0);
                erase((*p.add(i)).response.cast(), expected.len() + 1);
                free((*p.add(i)).response.cast());
            }
            assert!((*p.add(2)).response.is_null());
            assert!((*p.add(3)).response.is_null());
            free(p.cast());
        }
    }
    struct Failing {
        left: usize,
        live: usize,
        cleared: usize,
    }
    impl Allocator for Failing {
        unsafe fn allocate(&mut self, n: usize) -> *mut c_void {
            if self.left == 0 {
                return ptr::null_mut();
            }
            self.left -= 1;
            self.live += 1;
            calloc(1, n)
        }
        unsafe fn release(&mut self, p: *mut c_void, n: usize) {
            self.live -= 1;
            if n < 32 {
                assert!(std::slice::from_raw_parts(p.cast::<u8>(), n)
                    .iter()
                    .all(|v| *v == 0));
                self.cleared += 1;
            }
            free(p);
        }
    }
    #[test]
    fn every_partial_failure_erases_and_frees_all_owned_responses() {
        unsafe {
            let input = [reply(b"first", 1), reply(b"second", 1), reply(b"third", 1)];
            for left in 0..4 {
                let mut a = Failing {
                    left,
                    live: 0,
                    cleared: 0,
                };
                assert_eq!(pack(&input, &mut a).unwrap_err(), 5);
                assert_eq!(a.live, 0);
                assert_eq!(a.cleared, left.saturating_sub(1));
            }
        }
    }
    #[test]
    fn invalid_counts_styles_nul_and_null_spans_refuse() {
        unsafe {
            let mut p = ptr::null_mut();
            let input = reply(b"x", 1);
            assert_eq!(fllm_pam_responses(&input, 33, &mut p), 19);
            assert!(p.is_null());
            assert_eq!(fllm_pam_responses(ptr::null(), 1, &mut p), 19);
            for input in [
                reply(b"x", 99),
                reply(b"x\0y", 1),
                ReplyInput {
                    data: ptr::null(),
                    len: 2,
                    style: 1,
                },
            ] {
                assert_eq!(fllm_pam_responses(&input, 1, &mut p), 19);
                assert!(p.is_null());
            }
        }
    }
    #[test]
    fn maximum_batch_preserves_each_index() {
        unsafe {
            let texts: Vec<_> = (0..32).map(|i| format!("dummy-{i}")).collect();
            let inputs: Vec<_> = texts.iter().map(|s| reply(s.as_bytes(), 1)).collect();
            let mut p = ptr::null_mut();
            assert_eq!(fllm_pam_responses(inputs.as_ptr(), 32, &mut p), 0);
            for (i, text) in texts.iter().enumerate() {
                assert_eq!(
                    std::ffi::CStr::from_ptr((*p.add(i)).response).to_bytes(),
                    text.as_bytes()
                );
                erase((*p.add(i)).response.cast(), text.len() + 1);
                free((*p.add(i)).response.cast());
            }
            free(p.cast());
        }
    }
}
