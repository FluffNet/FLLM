// SPDX-FileCopyrightText: 2013 Abdurrahman AVCI <abdurrahmanavci@gmail.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Single original seat registration and asynchronous property revisions.
//! Seat availability is not desktop/authentication/physical-safety authority.
use crate::Text;
use std::collections::{BTreeMap, BTreeSet};
struct Row {
    path: Vec<u16>,
    token: u64,
    revision: u64,
    in_flight: u64,
    refresh: bool,
    graphical: bool,
}
#[derive(Default)]
pub struct Seats {
    next: u64,
    initialized: bool,
    stopped: bool,
    snapshot_complete: bool,
    observed: BTreeSet<Vec<u16>>,
    system: BTreeMap<Vec<u16>, Row>,
    active: BTreeMap<Vec<u16>, u64>,
    retiring: BTreeMap<Vec<u16>, u64>,
}
impl Seats {
    fn token(&mut self) -> u64 {
        match self.next.checked_add(1) {
            Some(n) => {
                self.next = n;
                n
            }
            None => 0,
        }
    }
    fn add(&mut self, name: Vec<u16>, path: Vec<u16>, snapshot: bool) -> u64 {
        if self.stopped {
            return 0;
        }
        if snapshot && self.observed.contains(&name) {
            return 0;
        }
        if !snapshot && !self.snapshot_complete {
            self.observed.insert(name.clone());
        }
        if self.system.get(&name).is_some_and(|r| r.path == path) {
            return 0;
        }
        let token = self.token();
        if token == 0 {
            return 0;
        }
        self.system.insert(
            name,
            Row {
                path,
                token,
                revision: 0,
                in_flight: 0,
                refresh: false,
                graphical: false,
            },
        );
        token
    }
    fn remove(&mut self, name: &[u16], path: &[u16]) -> bool {
        if self.stopped {
            return false;
        }
        if !self.snapshot_complete {
            self.observed.insert(name.to_vec());
        }
        if self.system.get(name).is_some_and(|r| r.path == path) {
            self.system.remove(name);
            true
        } else {
            false
        }
    }
    fn row(&mut self, name: &[u16], token: u64) -> Option<&mut Row> {
        self.system
            .get_mut(name)
            .filter(|r| r.token == token && token != 0)
    }
    fn read(&mut self, name: &[u16], token: u64) -> u64 {
        let Some(r) = self.row(name, token) else {
            return 0;
        };
        match r.revision.checked_add(1) {
            Some(n) => {
                r.revision = n;
                n
            }
            None => {
                r.token = 0;
                0
            }
        }
    }
    fn request(&mut self, name: &[u16], token: u64) -> u64 {
        let revision = self.read(name, token);
        if revision == 0 {
            return 0;
        }
        let r = self.row(name, token).unwrap();
        if r.in_flight != 0 {
            r.refresh = true;
            return 0;
        }
        r.in_flight = revision;
        r.refresh = false;
        revision
    }
    fn complete(&mut self, name: &[u16], token: u64, revision: u64) -> u64 {
        let Some(r) = self.row(name, token) else {
            return 0;
        };
        if revision == 0 || r.in_flight != revision {
            return 0;
        }
        r.in_flight = 0;
        if !std::mem::take(&mut r.refresh) {
            return 0;
        }
        r.in_flight = r.revision;
        r.in_flight
    }
    fn observed(&mut self, name: &[u16], token: u64, value: bool) -> i32 {
        let revision = self.read(name, token);
        if revision == 0 {
            return -1;
        }
        // A complete newer notification supersedes a queued refresh. The old
        // outstanding call still drains, but cannot overwrite this observation.
        self.row(name, token).unwrap().refresh = false;
        self.update(name, token, revision, value)
    }
    fn update(&mut self, name: &[u16], token: u64, revision: u64, value: bool) -> i32 {
        if revision == 0 && self.read(name, token) == 0 {
            return -1;
        }
        let Some(r) = self.row(name, token) else {
            return -1;
        };
        if revision != 0 && revision != r.revision {
            return -1;
        }
        if r.graphical == value {
            return 0;
        }
        r.graphical = value;
        if value {
            2
        } else {
            1
        }
    }
    fn begin(&mut self, name: Vec<u16>) -> u64 {
        if self.stopped {
            return 0;
        }
        if self.active.contains_key(&name) || self.retiring.contains_key(&name) {
            return 0;
        }
        let token = self.token();
        if token != 0 {
            self.active.insert(name, token);
        }
        token
    }
}
#[no_mangle]
pub extern "C" fn fllm_seats_new() -> *mut Seats {
    Box::into_raw(Box::new(Seats::default()))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seats_free(p: *mut Seats) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_seats_initialize(p: &mut Seats) -> bool {
    !p.stopped && !std::mem::replace(&mut p.initialized, true)
}
#[no_mangle]
pub extern "C" fn fllm_seats_shutdown(p: &mut Seats) {
    p.stopped = true;
    p.initialized = true;
    p.snapshot_complete = true;
    p.observed.clear();
    p.system.clear();
    p.active.clear();
    p.retiring.clear();
}
#[no_mangle]
pub extern "C" fn fllm_seats_snapshot_end(p: &mut Seats) {
    p.observed.clear();
    p.snapshot_complete = true;
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seats_add(
    p: &mut Seats,
    name: Text,
    path: Text,
    snapshot: bool,
) -> u64 {
    p.add(name.copy(), path.copy(), snapshot)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seats_remove(p: &mut Seats, name: Text, path: Text) -> bool {
    p.remove(&name.copy(), &path.copy())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seats_read(p: &mut Seats, name: Text, token: u64) -> u64 {
    p.read(&name.copy(), token)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seats_request(p: &mut Seats, name: Text, token: u64) -> u64 {
    p.request(&name.copy(), token)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seats_complete(
    p: &mut Seats,
    name: Text,
    token: u64,
    revision: u64,
) -> u64 {
    p.complete(&name.copy(), token, revision)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seats_pending(
    p: &mut Seats,
    name: Text,
    token: u64,
    revision: u64,
) -> bool {
    revision != 0
        && p.row(&name.copy(), token)
            .is_some_and(|r| r.in_flight == revision)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seats_observed(
    p: &mut Seats,
    name: Text,
    token: u64,
    value: bool,
) -> i32 {
    p.observed(&name.copy(), token, value)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seats_update(
    p: &mut Seats,
    name: Text,
    token: u64,
    revision: u64,
    value: bool,
) -> i32 {
    p.update(&name.copy(), token, revision, value)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seats_begin(p: &mut Seats, name: Text) -> u64 {
    p.begin(name.copy())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seats_matches(p: &Seats, name: Text, token: u64) -> bool {
    token != 0 && p.active.get(&name.copy()) == Some(&token)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seats_end(p: &mut Seats, name: Text) -> u64 {
    let name = name.copy();
    let Some(token) = p.active.remove(&name) else {
        return 0;
    };
    p.retiring.insert(name, token);
    token
}
#[no_mangle]
pub unsafe extern "C" fn fllm_seats_drained(p: &mut Seats, name: Text, token: u64) -> bool {
    let name = name.copy();
    if token == 0 || p.retiring.get(&name) != Some(&token) {
        return false;
    }
    p.retiring.remove(&name);
    !p.stopped && p.system.get(&name).is_some_and(|row| row.graphical)
}
#[cfg(test)]
mod tests {
    use super::*;
    fn text(s: &str) -> Vec<u16> {
        s.encode_utf16().collect()
    }
    #[test]
    fn enumeration_cannot_recreate_removed_or_replace_newer_seats() {
        let mut s = Seats::default();
        let name = text("seat0");
        let old = text("/old");
        let new = text("/new");
        assert!(!s.remove(&name, &old));
        assert_eq!(s.add(name.clone(), old.clone(), true), 0);
        let generation = s.add(name.clone(), new.clone(), false);
        assert_ne!(generation, 0);
        assert_eq!(s.add(name.clone(), old.clone(), true), 0);
        assert!(!s.remove(&name, &old));
        assert_eq!(s.system[&name].token, generation);
        assert_eq!(s.add(name, new, false), 0);
    }
    #[test]
    fn property_notification_retires_older_initial_reply_and_repeated_values() {
        let mut s = Seats::default();
        let name = text("seat0");
        let g = s.add(name.clone(), text("/seat"), false);
        let r = s.read(&name, g);
        assert_eq!(s.update(&name, g, 0, true), 2);
        assert_eq!(s.update(&name, g, r, false), -1);
        assert_eq!(s.update(&name, g, 0, true), 0);
        let newer = s.read(&name, g);
        assert_eq!(s.update(&name, g, newer, false), 1);
        assert_eq!(s.update(&name, g, newer, false), 0);
    }
    #[test]
    fn changed_paths_and_late_removed_generations_cannot_change_new_seat() {
        let mut s = Seats::default();
        let name = text("seat0");
        let old = s.add(name.clone(), text("/old"), false);
        let r = s.read(&name, old);
        let new = s.add(name.clone(), text("/new"), false);
        assert_ne!(new, old);
        assert_eq!(s.update(&name, old, r, true), -1);
        assert_eq!(s.update(&name, new, 0, true), 2);
    }
    #[test]
    fn duplicate_creation_and_removed_pending_constructor_have_exact_tokens() {
        let mut s = Seats::default();
        let name = text("seat0");
        let first = s.begin(name.clone());
        assert_ne!(first, 0);
        assert_eq!(s.begin(name.clone()), 0);
        let retired = unsafe { fllm_seats_end(&mut s, Text::view(&name)) };
        assert_eq!(retired, first);
        assert_eq!(s.begin(name.clone()), 0);
        assert!(!unsafe { fllm_seats_drained(&mut s, Text::view(&name), first + 1) });
        assert_eq!(s.begin(name.clone()), 0);
        assert!(!unsafe { fllm_seats_drained(&mut s, Text::view(&name), first) });
        let second = s.begin(name.clone());
        assert_ne!(first, second);
        assert_eq!(s.active[&name], second);
        s.next = u64::MAX;
        assert_eq!(s.begin(text("seat1")), 0);
    }
    #[test]
    fn replacement_waits_for_complete_original_teardown_and_latest_graphical_state() {
        let mut s = Seats::default();
        let name = text("seat0");
        let view = Text::view(&name);
        let generation = s.add(name.clone(), text("/original"), false);
        s.update(&name, generation, 0, true);
        let old = s.begin(name.clone());
        assert_eq!(unsafe { fllm_seats_end(&mut s, view) }, old);
        let next = s.add(name.clone(), text("/replacement"), false);
        assert_eq!(s.update(&name, next, 0, true), 2);
        assert_eq!(s.begin(name.clone()), 0);
        assert_eq!(unsafe { fllm_seats_end(&mut s, view) }, 0);
        assert!(unsafe { fllm_seats_drained(&mut s, view, old) });
        let active = s.begin(name.clone());
        assert_ne!(active, 0);
        assert!(!unsafe { fllm_seats_drained(&mut s, view, old) });
        assert_eq!(unsafe { fllm_seats_end(&mut s, view) }, active);
        s.update(&name, next, 0, false);
        assert!(!unsafe { fllm_seats_drained(&mut s, view, active) });
        assert!(s.retiring.is_empty());
        let last = s.begin(name.clone());
        unsafe {
            fllm_seats_end(&mut s, view);
        }
        fllm_seats_shutdown(&mut s);
        assert!(!unsafe { fllm_seats_drained(&mut s, view, last) });
    }
    #[test]
    fn shutdown_and_completed_snapshot_do_not_retain_churn_or_revive() {
        let mut s = Seats::default();
        fllm_seats_snapshot_end(&mut s);
        for n in 0..10000 {
            let name = text(&format!("seat{n}"));
            let path = text(&format!("/seat/{n}"));
            let token = s.add(name.clone(), path.clone(), false);
            assert_ne!(token, 0);
            assert_eq!(s.update(&name, token, 0, true), 2);
            assert!(s.remove(&name, &path));
        }
        assert!(s.system.is_empty());
        assert!(s.observed.is_empty());
        fllm_seats_shutdown(&mut s);
        assert!(!fllm_seats_initialize(&mut s));
        assert_eq!(s.add(text("seat0"), text("/seat"), false), 0);
        assert_eq!(s.begin(text("seat0")), 0);
        assert!(!s.remove(&text("seat0"), &text("/seat")));
    }
}

#[cfg(test)]
mod polling_tests {
    use super::*;
    #[test]
    fn burst_coalesces_without_applying_old_or_replaced_reply() {
        let name: Vec<_> = "seat0".encode_utf16().collect();
        let path: Vec<_> = "/seat".encode_utf16().collect();
        let mut p = Seats::default();
        let token = p.add(name.clone(), path.clone(), false);
        let original = p.request(&name, token);
        for _ in 0..10_000 {
            assert_eq!(p.request(&name, token), 0);
        }
        assert_eq!(p.update(&name, token, original, true), -1);
        let refresh = p.complete(&name, token, original);
        assert!(refresh > original);
        assert_eq!(p.complete(&name, token, original), 0);
        assert_eq!(p.update(&name, token, refresh, true), 2);
        assert_eq!(p.complete(&name, token, refresh), 0);
        let next = p.request(&name, token);
        assert_eq!(p.request(&name, token), 0);
        assert_eq!(p.observed(&name, token, false), 1);
        assert_eq!(p.complete(&name, token, next), 0);
        assert_eq!(p.update(&name, token, next, true), -1);
        let old = p.request(&name, token);
        p.remove(&name, &path);
        let replacement = p.add(name.clone(), path, false);
        assert_ne!(token, replacement);
        assert_eq!(p.complete(&name, token, old), 0);
        assert_eq!(p.observed(&name, token, true), -1);
        assert_ne!(p.request(&name, replacement), 0);
    }
}
