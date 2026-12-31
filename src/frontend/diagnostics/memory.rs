// SPDX-License-Identifier: GPL-2.0-or-later
use std::{io::Write, sync::{Mutex, OnceLock}, time::Instant};

#[derive(Default)]
struct Budget { records: u32, power_records: u32, events: u64, sampled: u64, last_ms: u64 }
impl Budget {
    fn admit(&mut self, phase: u32, now: u64) -> bool {
        if phase != 4 { self.events = self.events.saturating_add(1); }
        if self.records >= 360 { return false; }
        // Initial transitions retain before/after detail; subsequent bursts
        // share one minute budget. A timer records the last quiet boundary.
        let initial = (phase != 4 && self.records < 16) || (phase == 3 && self.power_records < 16);
        if !initial && (now.saturating_sub(self.last_ms) < 60_000 || self.events == self.sampled) { return false; }
        self.records += 1;
        if phase == 3 { self.power_records += 1; }
        self.last_ms = now;
        self.sampled = self.events;
        true
    }
}
struct State { start: Instant, budget: Budget, live: [u64; 3] }
static STATE: OnceLock<Mutex<State>> = OnceLock::new();
fn state() -> &'static Mutex<State> { STATE.get_or_init(|| Mutex::new(State {
    start: Instant::now(), budget: Budget::default(), live: [0; 3],
})) }
#[no_mangle]
pub extern "C" fn fllm_memory_count(kind: u32, add: bool) {
    if let Ok(mut s) = state().lock() { if let Some(n) = s.live.get_mut(kind as usize) {
        *n = if add { n.saturating_add(1) } else { n.saturating_sub(1) };
    }}
}
#[no_mangle]
pub extern "C" fn fllm_memory_event(phase: u32, output: u64, controls: i32, screen_off: i32) {
    let phase_name = match phase { 0 => "created", 1 => "removing", 2 => "retired", 3 => "screen-off-request", 4 => "settled", _ => return };
    let Ok(mut s) = state().lock() else { return };
    let elapsed = s.start.elapsed().as_millis().min(u64::MAX as u128) as u64;
    if !s.budget.admit(phase, elapsed) { return; }
    let mut line = format!("FLLM_MEMORY v=1 build={} pid={} elapsed_ms={} event={} record={} phase={} output={} windows={} roots={} plugins={} controls_s={} screen_off_s={} detail=false",
        option_env!("FLLM_DIAGNOSTIC_BUILD").unwrap_or("unknown"), std::process::id(), elapsed,
        s.budget.events, s.budget.records, phase_name, output, s.live[0], s.live[1], s.live[2], controls, screen_off);
    if s.budget.records == 360 { line.push_str(" budget_exhausted=true"); }
    // Do not panic if the journal closes. No user strings, input, paths or
    // memory contents are collected. Each record is bounded independently.
    let _ = writeln!(std::io::stderr().lock(), "{line}");
}
#[cfg(test)] mod tests {
    use super::*;
    #[test] fn initial_then_rate_limited() {
        let mut b = Budget::default();
        for _ in 0..16 { assert!(b.admit(0, 0)); }
        assert!(!b.admit(1, 1)); assert!(!b.admit(4, 59_999));
        assert!(b.admit(4, 60_000)); assert!(!b.admit(4, 120_000));
        assert!(b.admit(2, 120_000));
    }
    #[test] fn lifetime_budget_does_not_reset() {
        let mut b = Budget::default();
        for n in 0..360 { assert!(b.admit(0, n * 60_000)); }
        assert!(!b.admit(0, u64::MAX)); assert_eq!(b.records, 360);
    }
    #[test] fn power_requests_have_independent_initial_budget() {
        let mut b = Budget::default();
        for _ in 0..16 { assert!(b.admit(0, 0)); }
        for _ in 0..16 { assert!(b.admit(3, 1)); }
        assert!(!b.admit(3, 2)); assert_eq!(b.records, 32);
    }
    #[test] fn quiet_timer_does_not_log_forever() { let mut b=Budget::default(); assert!(!b.admit(4,60_000)); assert!(b.admit(0,60_000)); assert!(!b.admit(4,120_000)); }
}

mod incident;

fn pending(component: &str) -> Option<String> {
    use incident::{read, valid_id};

    let current = read(component, "active").unwrap_or_default();
    let current_id = current.lines().next();
    for field in ["oom", "warning"] {
        let Some(id) = read(component, field) else {
            continue;
        };
        let ack = read(component, &format!("{field}-ack"));
        if !valid_id(&id) || ack.as_deref() == Some(&id) {
            continue;
        }
        if field == "warning" && read(component, "oom").as_deref() == Some(&id) {
            continue;
        }
        let mut state = field;
        if field == "oom" && current_id.is_some_and(|v| v != id && valid_id(v)) {
            state = "restarted";
        }
        return Some(format!("{component}/{state}/{id}"));
    }
    None
}

#[cfg(test)]
mod incident_tests {
    use super::incident::{write, COMPONENTS};
    use super::pending;
    use std::{env, fs};

    #[test]
    fn outage_recovery_and_dismissal_survive_missing_views() {
        // Only this test uses incident storage in this test executable.
        let dir = env::temp_dir().join(format!("fllm-incident-test-{}", std::process::id()));
        fs::create_dir(&dir).unwrap();
        env::set_var("XDG_RUNTIME_DIR", &dir);
        let first = "1".repeat(32);
        let next = "2".repeat(32);
        for name in COMPONENTS {
            assert_eq!(pending(name), None);
            write(name, "warning", &first).unwrap();
            assert_eq!(pending(name), Some(format!("{name}/warning/{first}")));
            write(name, "warning-ack", &first).unwrap();
            assert_eq!(pending(name), None);
            write(name, "oom", &first).unwrap();
            assert_eq!(pending(name), Some(format!("{name}/oom/{first}")));
            write(name, "active", &format!("{next}\ngroup")).unwrap();
            assert_eq!(pending(name), Some(format!("{name}/restarted/{first}")));
            write(name, "oom-ack", &first).unwrap();
            assert_eq!(pending(name), None);
        }
        fs::remove_dir_all(dir).unwrap();
    }
}

// Qt receives only locally constructed ASCII component/state/invocation tokens.
#[no_mangle]
pub unsafe extern "C" fn fllm_pending_incident(buffer: *mut u8, capacity: usize) -> usize {
    for component in incident::COMPONENTS {
        if let Some(token) = pending(component) {
            if token.len() <= capacity && !buffer.is_null() {
                unsafe { std::ptr::copy_nonoverlapping(token.as_ptr(), buffer, token.len()) };
                return token.len();
            }
        }
    }
    0
}

#[no_mangle]
pub unsafe extern "C" fn fllm_dismiss_incident(buffer: *const u8, length: usize) {
    if buffer.is_null() || length > 64 { return; }
    let bytes = unsafe { std::slice::from_raw_parts(buffer, length) };
    let Ok(token) = std::str::from_utf8(bytes) else { return };
    let parts: Vec<_> = token.split('/').collect();
    if let [component, state, id] = parts.as_slice() {
        if incident::COMPONENTS.contains(component) && incident::valid_id(id) {
            let field = match *state {
                "warning" => "warning-ack",
                "oom" | "restarted" => "oom-ack",
                _ => return,
            };
            if let Err(e) = incident::write(component, field, id) {
                eprintln!("FLLM memory notification acknowledgement failed: {e}");
            }
        }
    }
}

#[no_mangle]
pub extern "C" fn fllm_plain_wallpaper() -> bool {
    incident::read("wallpaper", "oom").is_some_and(|s| incident::valid_id(&s))
}

#[no_mangle]
pub extern "C" fn fllm_plain_greeter() -> bool {
    incident::read("greeter", "oom").is_some_and(|s| incident::valid_id(&s))
}
