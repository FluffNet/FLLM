// SPDX-License-Identifier: GPL-2.0-or-later
use std::{fs::File, io::{Read, Write}, sync::{Mutex, OnceLock}, time::Instant};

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
struct State { start: Instant, budget: Budget, live: [u64; 3], last_transition: Option<(u64, u64, &'static str)>, detail: bool }
static STATE: OnceLock<Mutex<State>> = OnceLock::new();
fn state() -> &'static Mutex<State> { STATE.get_or_init(|| Mutex::new(State {
    start: Instant::now(), budget: Budget::default(), live: [0; 3], last_transition: None,
    detail: std::env::var_os("FLLM_MEMORY_DIAGNOSTICS").is_some_and(|v| v == "1"),
})) }
#[no_mangle]
pub extern "C" fn fllm_memory_count(kind: u32, add: bool) {
    if let Ok(mut s) = state().lock() { if let Some(n) = s.live.get_mut(kind as usize) {
        *n = if add { n.saturating_add(1) } else { n.saturating_sub(1) };
    }}
}
fn status(text: &str) -> [Option<u64>; 4] {
    let mut out = [None; 4];
    for line in text.lines() {
        for (i, key) in ["VmRSS:", "RssAnon:", "RssFile:", "RssShmem:"].iter().enumerate() {
            if let Some(value) = line.strip_prefix(key) {
                let mut parts = value.split_whitespace();
                let number = parts.next().and_then(|v| v.parse().ok());
                if parts.next() == Some("kB") && parts.next().is_none() { out[i] = number; }
            }
        }
    }
    out
}
fn read_status() -> [Option<u64>; 4] {
    let mut text = String::new();
    if File::open("/proc/self/status").and_then(|f| f.take(16_385).read_to_string(&mut text)).is_err() || text.len() > 16_384 { return [None; 4]; }
    status(&text)
}
#[cfg(all(target_os = "linux", target_env = "gnu"))]
fn allocator() -> String {
    #[repr(C)] struct Info { arena: usize, ordblks: usize, smblks: usize, hblks: usize, hblkhd: usize, usmblks: usize, fsmblks: usize, uordblks: usize, fordblks: usize, keepcost: usize }
    unsafe extern "C" { fn mallinfo2() -> Info; }
    let i = unsafe { mallinfo2() };
    format!("heap_used_bytes={} heap_free_bytes={} heap_arena_bytes={} heap_mmap_bytes={}", i.uordblks, i.fordblks, i.arena, i.hblkhd)
}
#[cfg(not(all(target_os = "linux", target_env = "gnu")))]
fn allocator() -> String { "heap=unavailable".into() }
fn append_process_memory(line: &mut String) {
    for (key, value) in ["rss_kib", "anon_kib", "file_kib", "shmem_kib"].iter().zip(read_status()) {
        line.push_str(&format!(" {key}={}", value.map(|v| v.to_string()).unwrap_or_else(|| "unknown".into())));
    }
    line.push(' ');
    line.push_str(&allocator());
}
#[no_mangle]
pub extern "C" fn fllm_memory_event(phase: u32, output: u64, controls: i32, screen_off: i32) {
    let phase_name = match phase { 0 => "created", 1 => "removing", 2 => "retired", 3 => "screen-off-request", 4 => "settled", _ => return };
    let Ok(mut s) = state().lock() else { return };
    let elapsed = s.start.elapsed().as_millis().min(u64::MAX as u128) as u64;
    if phase != 4 {
        s.last_transition = Some((elapsed, output, phase_name));
    }
    if s.detail && phase == 4 {
        let (last_ms, last_output, last_phase) = s.last_transition.unwrap_or((0, 0, "none"));
        let mut sample = format!("FLLM_MEMORY_PROCESS v=1 pid={} elapsed_ms={elapsed} last_phase={last_phase} last_output={last_output} last_phase_ms={last_ms} windows={} roots={} plugins={}",
            std::process::id(), s.live[0], s.live[1], s.live[2]);
        append_process_memory(&mut sample);
        let _ = writeln!(std::io::stderr().lock(), "{sample}");
    }
    if !s.budget.admit(phase, elapsed) { return; }
    let mut line = format!("FLLM_MEMORY v=1 build={} pid={} elapsed_ms={} event={} record={} phase={} output={} windows={} roots={} plugins={} controls_s={} screen_off_s={} detail={}",
        option_env!("FLLM_DIAGNOSTIC_BUILD").unwrap_or("unknown"), std::process::id(), elapsed,
        s.budget.events, s.budget.records, phase_name, output, s.live[0], s.live[1], s.live[2], controls, screen_off, s.detail);
    if s.detail {
        append_process_memory(&mut line);
    }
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
    #[test] fn parse_only_selected_numeric_fields() {
        assert_eq!(status("Name:\tsecret\nVmRSS: 12 kB\nRssAnon: 9 kB\nRssFile: nope kB\nRssShmem: 3 bytes\n"), [Some(12),Some(9),None,None]);
        assert_eq!(status("VmRSS: 18446744073709551616 kB\n"), [None;4]);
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

// Qt receives only locally constructed ASCII component/state/invocation tokens.
#[no_mangle]
pub unsafe extern "C" fn fllm_pending_incident(buffer: *mut u8, capacity: usize) -> usize {
    for component in incident::COMPONENTS {
        if let Some(token) = incident::pending(component) {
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
