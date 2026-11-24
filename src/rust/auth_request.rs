// SPDX-FileCopyrightText: 2013 Martin Bříza <mbriza@redhat.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: LGPL-2.1-or-later
//! Response completion never crosses an original request generation.
#[derive(Default)]
pub struct Request {
    generation: u64,
    active: bool,
    finished: bool,
    automatic: bool,
    answered: Vec<bool>,
}
#[no_mangle]
pub extern "C" fn fllm_auth_request_new() -> *mut Request {
    Box::into_raw(Box::default())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_auth_request_free(p: *mut Request) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_auth_request_begin(p: &mut Request, count: usize, active: bool) -> u64 {
    p.answered.clear();
    p.active = false;
    p.finished = true;
    let Some(generation) = p.generation.checked_add(1) else {
        return 0;
    };
    p.generation = generation;
    // Counts come from the Qt request bridge; the original protocol is PAM,
    // whose maximum batch is 32. Refuse invalid batches rather than allocating
    // an unbounded completion vector or creating incomplete authority.
    if count > 32 {
        return 0;
    }
    p.answered.resize(count, false);
    p.active = active;
    p.finished = !active;
    generation
}
#[no_mangle]
pub extern "C" fn fllm_auth_request_done(p: &mut Request) -> bool {
    if !p.active || p.finished {
        false
    } else {
        p.finished = true;
        true
    }
}
#[no_mangle]
pub extern "C" fn fllm_auth_request_seed(
    p: &mut Request,
    generation: u64,
    index: usize,
    answered: bool,
) {
    if generation != 0 && generation == p.generation && p.active && !p.finished {
        if let Some(slot) = p.answered.get_mut(index) {
            *slot = answered;
        }
    }
}
#[no_mangle]
pub extern "C" fn fllm_auth_request_response(
    p: &mut Request,
    generation: u64,
    index: usize,
    answered: bool,
) -> bool {
    if generation == 0 || generation != p.generation || !p.active || p.finished {
        return false;
    }
    let Some(slot) = p.answered.get_mut(index) else {
        return false;
    };
    *slot = answered;
    if p.automatic && !p.answered.is_empty() && p.answered.iter().all(|v| *v) {
        fllm_auth_request_done(p)
    } else {
        false
    }
}
#[no_mangle]
pub extern "C" fn fllm_auth_request_automatic(p: &Request) -> bool {
    p.automatic
}
#[no_mangle]
pub extern "C" fn fllm_auth_request_set_automatic(p: &mut Request, value: bool) -> bool {
    let changed = p.automatic != value;
    p.automatic = value;
    changed
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn completion_is_once_and_old_generations_cannot_complete_new_prompts() {
        let mut p = Request::default();
        assert!(!fllm_auth_request_done(&mut p));
        fllm_auth_request_set_automatic(&mut p, true);
        let old = fllm_auth_request_begin(&mut p, 2, true);
        assert!(!fllm_auth_request_response(&mut p, old, 0, true));
        let current = fllm_auth_request_begin(&mut p, 2, true);
        assert!(!fllm_auth_request_response(&mut p, old, 1, true));
        assert!(!fllm_auth_request_response(&mut p, current, 1, true));
        assert!(fllm_auth_request_response(&mut p, current, 0, true));
        assert!(!fllm_auth_request_response(&mut p, current, 0, true));
        assert!(!fllm_auth_request_done(&mut p));
        fllm_auth_request_begin(&mut p, 0, false);
        assert!(!fllm_auth_request_done(&mut p));
    }
    #[test]
    fn automatic_mode_can_change_after_request_creation() {
        let mut p = Request::default();
        let generation = fllm_auth_request_begin(&mut p, 2, true);
        assert!(!fllm_auth_request_response(&mut p, generation, 0, true));
        assert!(fllm_auth_request_set_automatic(&mut p, true));
        assert!(fllm_auth_request_response(&mut p, generation, 1, true));
    }
    #[test]
    fn malformed_and_exhausted_generations_never_complete() {
        let mut p = Request::default();
        assert_eq!(fllm_auth_request_begin(&mut p, usize::MAX, true), 0);
        assert!(!fllm_auth_request_done(&mut p));
        p.generation = u64::MAX;
        assert_eq!(fllm_auth_request_begin(&mut p, 1, true), 0);
        assert!(!fllm_auth_request_done(&mut p));
    }
}
