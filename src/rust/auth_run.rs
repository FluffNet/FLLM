// SPDX-FileCopyrightText: 2013 Martin Bříza <mbriza@redhat.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: LGPL-2.1-or-later
//! One helper generation and one accepted transport per original start. A
//! retired generation may deliver diagnostics, never new authentication work.
use std::sync::atomic::{AtomicI64, Ordering};
static NEXT: AtomicI64 = AtomicI64::new(1);
#[derive(Default)]
pub struct Run {
    id: i64,
    active: bool,
    bound: bool,
}
impl Run {
    fn start(&mut self) -> i64 {
        if self.active {
            return 0;
        }
        let mut id = NEXT.load(Ordering::Relaxed);
        loop {
            let Some(next) = id.checked_add(1) else {
                return 0;
            };
            match NEXT.compare_exchange_weak(id, next, Ordering::Relaxed, Ordering::Relaxed) {
                Ok(_) => break,
                Err(current) => id = current,
            }
        }
        *self = Self {
            id,
            active: true,
            bound: false,
        };
        id
    }
    fn bind(&mut self, id: i64) -> bool {
        if !self.active || self.bound || id != self.id || id <= 0 {
            return false;
        }
        self.bound = true;
        true
    }
    fn accepts(&self, id: i64, diagnostic: bool) -> bool {
        self.bound && id == self.id && (self.active || diagnostic)
    }
}
#[no_mangle]
pub extern "C" fn fllm_auth_run_new() -> *mut Run {
    Box::into_raw(Box::default())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_auth_run_free(p: *mut Run) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_auth_run_start(p: &mut Run) -> i64 {
    p.start()
}
#[no_mangle]
pub extern "C" fn fllm_auth_run_bind(p: &mut Run, id: i64) -> bool {
    p.bind(id)
}
#[no_mangle]
pub extern "C" fn fllm_auth_run_accepts(p: &Run, id: i64, diagnostic: bool) -> bool {
    p.accepts(id, diagnostic)
}
#[no_mangle]
pub extern "C" fn fllm_auth_run_original(p: &Run, id: i64) -> bool {
    p.id == id
}
#[no_mangle]
pub extern "C" fn fllm_auth_run_retire(p: &mut Run, id: i64) {
    if id == p.id {
        p.active = false;
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn original_generation_binds_once_and_retirement_only_allows_diagnostics() {
        let mut p = Run::default();
        let first = p.start();
        assert!(first > 0);
        assert_eq!(p.start(), 0);
        assert!(!p.bind(first + 1));
        assert!(p.bind(first));
        assert!(!p.bind(first));
        assert!(p.accepts(first, false));
        fllm_auth_run_retire(&mut p, first + 1);
        assert!(p.accepts(first, false));
        fllm_auth_run_retire(&mut p, first);
        assert!(!p.accepts(first, false));
        assert!(p.accepts(first, true));
        assert!(!p.bind(first));
        let second = p.start();
        assert!(second > first);
        assert!(!fllm_auth_run_original(&p, first));
        assert!(fllm_auth_run_original(&p, second));
        assert!(!p.accepts(first, true));
        assert!(!p.bind(first));
        assert!(p.bind(second));
        fllm_auth_run_retire(&mut p, first);
        assert!(p.accepts(second, false));
    }
    #[test]
    fn independent_auth_objects_never_share_a_generation() {
        let mut first = Run::default();
        let mut second = Run::default();
        assert_ne!(first.start(), second.start());
        assert!(!first.bind(second.id));
        assert!(!second.bind(first.id));
    }
}

// A single system PAM batch is at most 32 messages. Prediction may add one
// response per message. Bound the unchanged transport independently of that ABI.
#[no_mangle]
pub extern "C" fn fllm_auth_prompt_count_valid(count: i32) -> bool {
    (0..=64).contains(&count)
}
#[no_mangle]
pub extern "C" fn fllm_auth_prompt_kind_valid(kind: i32) -> bool {
    matches!(kind, 0 | 1 | 0x10 | 0x11 | 0x12 | 0x80 | 0x81)
}
