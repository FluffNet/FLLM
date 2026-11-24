// SPDX-FileCopyrightText: 2013 Abdurrahman AVCI <abdurrahmanavci@gmail.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! One original greeter helper across pending start, stop and completion. This
//! does not replace the existing stop-job completion and desktop-reuse guards.
#[derive(Clone, Copy, PartialEq, Eq)]
enum Phase {
    Idle,
    Starting,
    Running,
    Stopping,
}
pub struct Process {
    generation: u64,
    phase: Phase,
}
impl Process {
    fn begin(&mut self) -> u64 {
        if self.phase != Phase::Idle {
            return 0;
        }
        let Some(next) = self.generation.checked_add(1) else {
            return 0;
        };
        self.generation = next;
        self.phase = Phase::Starting;
        next
    }
    fn accepts(&self, generation: u64) -> bool {
        generation != 0 && generation == self.generation && self.phase != Phase::Idle
    }
}
#[no_mangle]
pub extern "C" fn fllm_greeter_process_new() -> *mut Process {
    Box::into_raw(Box::new(Process {
        generation: 0,
        phase: Phase::Idle,
    }))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_process_free(p: *mut Process) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_greeter_process_begin(p: &mut Process) -> u64 {
    p.begin()
}
#[no_mangle]
pub extern "C" fn fllm_greeter_process_accepts(p: &Process, generation: u64) -> bool {
    p.accepts(generation)
}
#[no_mangle]
pub extern "C" fn fllm_greeter_process_started(p: &mut Process, generation: u64, success: bool) {
    if p.accepts(generation) && p.phase == Phase::Starting && success {
        p.phase = Phase::Running;
    }
}
#[no_mangle]
pub extern "C" fn fllm_greeter_process_stop(p: &mut Process) -> bool {
    if matches!(p.phase, Phase::Idle | Phase::Stopping) {
        return false;
    }
    p.phase = Phase::Stopping;
    true
}
#[no_mangle]
pub extern "C" fn fllm_greeter_process_finished(p: &mut Process, generation: u64) -> bool {
    if !p.accepts(generation) {
        return false;
    }
    p.phase = Phase::Idle;
    true
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn start_and_stop_before_ready_retain_only_original_helper() {
        let mut p = Process {
            generation: 0,
            phase: Phase::Idle,
        };
        let original = p.begin();
        assert_ne!(original, 0);
        assert_eq!(p.begin(), 0); // Old m_started only changed after sessionStarted.
        assert!(fllm_greeter_process_stop(&mut p));
        fllm_greeter_process_started(&mut p, original, true);
        assert!(!fllm_greeter_process_stop(&mut p));
        assert_eq!(p.begin(), 0);
        assert!(fllm_greeter_process_finished(&mut p, original));
        assert!(!p.accepts(original));
        let next = p.begin();
        assert!(next > original);
        assert!(!fllm_greeter_process_finished(&mut p, original));
        assert!(p.accepts(next));
    }
    #[test]
    fn failed_start_waits_for_original_completion_and_epochs_never_wrap() {
        let mut p = Process {
            generation: 0,
            phase: Phase::Idle,
        };
        for _ in 0..100_000 {
            let generation = p.begin();
            assert_ne!(generation, 0);
            fllm_greeter_process_started(&mut p, generation, false);
            assert_eq!(p.begin(), 0);
            assert!(fllm_greeter_process_finished(&mut p, generation));
        }
        p.generation = u64::MAX;
        assert_eq!(p.begin(), 0);
    }
}
