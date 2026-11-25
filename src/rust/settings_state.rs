// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! KCM asynchronous completion cannot acknowledge edits made after submission.
#[derive(Default)]
pub struct State {
    revision: u64,
    exhausted: bool,
    force: bool,
    next: u64,
    pending: Option<(u64, u64)>,
    completed: Option<(u64, u64)>,
}
impl State {
    fn edit(&mut self, force: bool) {
        self.force = force;
        match self.revision.checked_add(1) {
            Some(n) => self.revision = n,
            None => self.exhausted = true,
        }
    }
    fn begin(&mut self) -> u64 {
        if self.pending.is_some() {
            return 0;
        }
        let Some(next) = self.next.checked_add(1) else {
            return 0;
        };
        self.next = next;
        self.pending = Some((next, self.revision));
        next
    }
    fn finish(&mut self, token: u64, success: bool) -> u32 {
        let Some((original, revision)) = self.pending else {
            return 0;
        };
        if original != token {
            return 0;
        }
        self.pending = None;
        if success && !self.exhausted && revision == self.revision {
            self.force = false;
            self.completed = Some((token, revision));
            1
        } else {
            self.force = true;
            2
        }
    }
}
#[no_mangle]
pub extern "C" fn fllm_settings_state_new() -> *mut State {
    Box::into_raw(Box::default())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_settings_state_free(p: *mut State) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_settings_state_edit(p: &mut State, force: bool) {
    p.edit(force);
}
#[no_mangle]
pub extern "C" fn fllm_settings_state_force(p: &State) -> bool {
    p.force
}
#[no_mangle]
pub extern "C" fn fllm_settings_state_begin(p: &mut State) -> u64 {
    p.begin()
}
#[no_mangle]
pub extern "C" fn fllm_settings_state_finish(p: &mut State, token: u64, success: bool) -> u32 {
    p.finish(token, success)
}
#[no_mangle]
pub extern "C" fn fllm_settings_state_ack_current(p: &State, token: u64) -> bool {
    !p.exhausted && p.completed == Some((token, p.revision))
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn late_success_cannot_clear_new_edits_or_another_job() {
        let mut s = State::default();
        s.edit(true);
        let first = s.begin();
        assert_ne!(first, 0);
        assert_eq!(s.begin(), 0);
        s.edit(false);
        assert_eq!(s.finish(first, true), 2);
        assert!(s.force);
        let second = s.begin();
        assert_ne!(second, first);
        assert_eq!(s.finish(first, true), 0);
        assert!(s.force);
        assert_eq!(s.finish(second, true), 1);
        assert!(!s.force);
        assert!(fllm_settings_state_ack_current(&s, second));
        s.edit(false);
        assert!(!fllm_settings_state_ack_current(&s, second));
        assert_eq!(s.finish(second, true), 0);
    }
    #[test]
    fn failed_or_lost_result_retains_dirty_state_and_wrap_cannot_acknowledge() {
        let mut s = State::default();
        let token = s.begin();
        assert_eq!(s.finish(token, false), 2);
        assert!(s.force);
        s.revision = u64::MAX;
        s.edit(false);
        let token = s.begin();
        assert_eq!(s.finish(token, true), 2);
        s.next = u64::MAX;
        assert_eq!(s.begin(), 0);
    }
}
