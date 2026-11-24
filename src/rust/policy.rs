// SPDX-License-Identifier: GPL-2.0-or-later
#[no_mangle]
pub extern "C" fn fllm_lockout_countdown(valid: bool, remaining: i64, elapsed_ms: i64) -> i64 {
    if !valid || !(0..=15_000).contains(&elapsed_ms) {
        -2
    } else if remaining > 0 {
        (remaining - elapsed_ms / 1000).max(0)
    } else {
        remaining
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_faillock_remaining(
    data: *const u8,
    len: usize,
    now: u64,
    deny: u32,
    interval: u32,
    unlock: u32,
) -> i64 {
    if len > 65536 || len % 64 != 0 || (len != 0 && data.is_null()) {
        return -2;
    }
    let bytes = if len == 0 {
        &[]
    } else {
        std::slice::from_raw_parts(data, len)
    };
    let mut latest = 0;
    let mut times = Vec::new();
    for row in bytes.chunks_exact(64) {
        let status = u16::from_ne_bytes(row[54..56].try_into().unwrap());
        let time = u64::from_ne_bytes(row[56..64].try_into().unwrap());
        if status & 1 == 0 {
            continue;
        }
        if time > now {
            return -2;
        }
        latest = latest.max(time);
        times.push(time);
    }
    let failures = times
        .iter()
        .filter(|&&t| latest - t < u64::from(interval))
        .count();
    if deny == 0 || failures < deny as usize {
        return 0;
    }
    if unlock == 0 {
        return -1;
    }
    let Some(end) = latest.checked_add(u64::from(unlock)) else {
        return -2;
    };
    if now > end {
        0
    } else {
        end.checked_sub(now)
            .and_then(|v| v.checked_add(1))
            .and_then(|v| i64::try_from(v).ok())
            .unwrap_or(-2)
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    fn tally(time: u64) -> [u8; 64] {
        let mut t = [0; 64];
        t[54..56].copy_from_slice(&1u16.to_ne_bytes());
        t[56..64].copy_from_slice(&time.to_ne_bytes());
        t
    }
    #[test]
    fn countdown_expiry_and_unknown() {
        assert_eq!(fllm_lockout_countdown(true, 20, 15000), 5);
        assert_eq!(fllm_lockout_countdown(true, 20, 15001), -2);
        assert_eq!(fllm_lockout_countdown(false, -1, 0), -2);
        assert_eq!(fllm_lockout_countdown(true, -1, 0), -1);
    }
    #[test]
    fn tally_exact_unlock_boundary() {
        unsafe {
            let t = tally(100);
            assert_eq!(fllm_faillock_remaining(t.as_ptr(), 64, 110, 1, 900, 10), 1);
            assert_eq!(fllm_faillock_remaining(t.as_ptr(), 64, 111, 1, 900, 10), 0);
        }
    }
    #[test]
    fn timestamp_overflow_refuses() {
        unsafe {
            let t = tally(u64::MAX);
            assert_eq!(
                fllm_faillock_remaining(t.as_ptr(), 64, u64::MAX, 1, 900, 10),
                -2
            );
        }
    }
    #[test]
    fn malformed_and_rollback() {
        unsafe {
            assert_eq!(
                fllm_faillock_remaining(std::ptr::null(), 64, 0, 1, 1, 1),
                -2
            );
            let t = tally(20);
            assert_eq!(fllm_faillock_remaining(t.as_ptr(), 64, 19, 1, 1, 1), -2);
        }
    }
}

use crate::Text;
use std::collections::BTreeSet;
pub struct Displays {
    connected: Vec<Vec<u16>>,
    available: BTreeSet<Vec<u16>>,
    preferred: Vec<u16>,
    overlap: usize,
    difference: usize,
    exact: bool,
}
#[no_mangle]
pub unsafe extern "C" fn fllm_displays_new(names: *const Text, len: usize) -> *mut Displays {
    let connected = if len == 0 {
        Vec::new()
    } else {
        std::slice::from_raw_parts(names, len)
            .iter()
            .map(|s| s.copy())
            .collect::<Vec<_>>()
    };
    let available = connected.iter().cloned().collect();
    Box::into_raw(Box::new(Displays {
        connected,
        available,
        preferred: Vec::new(),
        overlap: 0,
        difference: 0,
        exact: false,
    }))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_displays_free(p: *mut Displays) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_displays_offer(
    p: &mut Displays,
    primary: Text,
    names: *const Text,
    len: usize,
) {
    if p.exact {
        return;
    }
    let primary = primary.copy();
    if !p.available.contains(&primary) {
        return;
    }
    let names: BTreeSet<_> = if len == 0 {
        BTreeSet::new()
    } else {
        std::slice::from_raw_parts(names, len)
            .iter()
            .map(|s| s.copy())
            .collect()
    };
    if names == p.available {
        p.preferred = primary;
        p.exact = true;
        return;
    }
    let overlap = names.intersection(&p.available).count();
    let difference = names.len() + p.available.len() - 2 * overlap;
    if overlap > p.overlap || (overlap == p.overlap && difference < p.difference) {
        p.preferred = primary;
        p.overlap = overlap;
        p.difference = difference;
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_displays_result(p: &mut Displays, fallback: Text) -> Text {
    if p.preferred.is_empty() {
        let fallback = fallback.copy();
        p.preferred = if p.available.contains(&fallback) {
            fallback
        } else {
            p.connected.first().cloned().unwrap_or_default()
        };
    }
    Text::view(&p.preferred)
}
#[cfg(test)]
mod display_tests {
    use super::*;
    #[test]
    fn exact_and_partial_layout_selection() {
        unsafe {
            let a = [65];
            let b = [66];
            let c = [67];
            let names = [Text::view(&a), Text::view(&b)];
            let p = fllm_displays_new(names.as_ptr(), 2);
            fllm_displays_offer(&mut *p, Text::view(&a), names.as_ptr(), 1);
            fllm_displays_offer(&mut *p, Text::view(&b), names.as_ptr(), 2);
            assert_eq!(fllm_displays_result(&mut *p, Text::view(&c)).copy(), b);
            fllm_displays_free(p);
        }
    }
    #[test]
    fn fallback_and_empty() {
        unsafe {
            let p = fllm_displays_new(std::ptr::null(), 0);
            assert!(fllm_displays_result(&mut *p, Text::view(&[65]))
                .copy()
                .is_empty());
            fllm_displays_free(p);
        }
    }
}
