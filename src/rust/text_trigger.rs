// SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
//! Existing dormant prefix/expansion policies. This does not enable either
//! unfinished feature; Qt supplies its native Unicode whitespace classification.
use crate::Text;
use std::collections::BTreeMap;
type Space = extern "C" fn(u16) -> bool;
pub struct Trigger {
    prefix_mode: bool,
    prefix: u16,
    minimum: i32,
    query: Vec<u16>,
    active: bool,
    expansions: BTreeMap<Vec<u16>, Vec<u16>>,
    requires_key: bool,
    key: i32,
    pending: Vec<u16>,
    result: Vec<u16>,
}
#[repr(C)]
pub struct Result {
    action: u32,
    consume: bool,
    delete: i32,
    text: Text,
}
impl Trigger {
    fn new(prefix_mode: bool) -> Self {
        Self {
            prefix_mode,
            prefix: b':' as u16,
            minimum: 2,
            query: vec![],
            active: false,
            expansions: BTreeMap::new(),
            requires_key: true,
            key: 0x01000001,
            pending: vec![],
            result: vec![],
        }
    }
    fn reset(&mut self) {
        self.query.clear();
        self.active = false;
        self.pending.clear();
        self.result.clear();
    }
    fn event(&mut self, event: u32, text: &[u16], key: Option<i32>, space: Space) -> Result {
        self.result.clear();
        let (mut action, mut consume, mut delete) = (0, false, 0);
        if self.prefix_mode && matches!(event, 2 | 3) {
            let query = text
                .iter()
                .rposition(|c| *c == self.prefix)
                .map(|i| {
                    text[i + 1..]
                        .iter()
                        .take_while(|c| !space(**c))
                        .copied()
                        .collect::<Vec<_>>()
                })
                .unwrap_or_default();
            if !query.is_empty() && (self.minimum <= 0 || query.len() >= self.minimum as usize) {
                self.query = query;
                self.active = true;
                self.result = self.query.clone();
                action = 1;
            } else if self.active && query.is_empty() {
                self.active = false;
                self.query.clear();
                action = 2;
            }
        } else if !self.prefix_mode && event == 3 {
            let abbreviation = self
                .expansions
                .keys()
                .filter(|a| {
                    text.ends_with(a)
                        && (text.len() == a.len() || space(text[text.len() - a.len() - 1]))
                })
                .max_by_key(|a| a.len());
            if let Some(abbreviation) = abbreviation.filter(|a| !a.is_empty()) {
                if self.requires_key {
                    self.pending = abbreviation.clone();
                } else {
                    action = 4;
                    delete = abbreviation.len() as i32;
                    self.result = self.expansions[abbreviation].clone();
                }
            }
        } else if !self.prefix_mode && event == 0 && !self.pending.is_empty() {
            if key == Some(self.key) {
                action = 4;
                consume = true;
                delete = self.pending.len() as i32;
                self.result = self
                    .expansions
                    .get(&self.pending)
                    .cloned()
                    .unwrap_or_default();
            }
            self.pending.clear();
        }
        Result {
            action,
            consume,
            delete,
            text: Text::view(&self.result),
        }
    }
}
#[no_mangle]
pub extern "C" fn fllm_text_trigger_new(prefix: bool) -> *mut Trigger {
    Box::into_raw(Box::new(Trigger::new(prefix)))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_text_trigger_free(p: *mut Trigger) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_text_trigger_reset(p: &mut Trigger) {
    p.reset();
}
#[no_mangle]
pub extern "C" fn fllm_text_trigger_set(p: &mut Trigger, kind: u32, value: i32) {
    match kind {
        0 => p.prefix = value as u16,
        1 => p.minimum = value,
        2 => p.requires_key = value != 0,
        3 => p.key = value,
        _ => {}
    }
}
#[no_mangle]
pub extern "C" fn fllm_text_trigger_get(p: &Trigger, kind: u32) -> i32 {
    match kind {
        0 => p.prefix as i32,
        1 => p.minimum,
        2 => i32::from(p.requires_key),
        3 => p.key,
        _ => 0,
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_text_trigger_expansion(
    p: &mut Trigger,
    key: Text,
    value: Text,
    remove: bool,
) {
    let key = key.copy();
    if remove {
        p.expansions.remove(&key);
    } else {
        p.expansions.insert(key, value.copy());
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_text_trigger_event(
    p: &mut Trigger,
    event: u32,
    text: Text,
    has_key: bool,
    key: i32,
    space: Space,
) -> Result {
    p.event(event, &text.copy(), has_key.then_some(key), space)
}
#[cfg(test)]
mod tests {
    use super::*;
    extern "C" fn space(c: u16) -> bool {
        c == 32 || c == 10 || c == 0x2003
    }
    fn text(s: &str) -> Vec<u16> {
        s.encode_utf16().collect()
    }
    #[test]
    fn prefix_preserves_last_marker_minimum_and_reset_behavior() {
        let mut p = Trigger::new(true);
        assert_eq!(p.event(3, &text(":s"), None, space).action, 0);
        let r = p.event(2, &text("ignored :sun :moon rest"), None, space);
        assert_eq!(r.action, 1);
        assert_eq!(p.result, text("moon"));
        assert_eq!(p.event(3, &text(":m"), None, space).action, 0);
        assert!(p.active);
        assert_eq!(p.event(3, &text(":"), None, space).action, 2);
        assert!(!p.active);
        p.prefix = '@' as u16;
        p.minimum = 1;
        assert_eq!(
            p.event(3, &text("@שלום\u{2003}later"), None, space).action,
            1
        );
        assert_eq!(p.result, text("שלום"));
        p.reset();
        assert!(p.result.is_empty());
        assert!(!p.active);
    }
    #[test]
    fn expansion_retains_longest_boundary_pending_cancel_and_existing_disabled_policy() {
        let mut p = Trigger::new(false);
        p.expansions.insert(text("brb"), text("be right back"));
        p.expansions.insert(text("long brb"), text("longer"));
        assert_eq!(p.event(3, &text("long brb"), None, space).action, 0);
        assert_eq!(p.pending, text("long brb"));
        let r = p.event(0, &[], Some(0x01000001), space);
        assert_eq!(r.action, 4);
        assert!(r.consume);
        assert_eq!(r.delete, 8);
        assert_eq!(p.result, text("longer"));
        p.event(3, &text("brb"), None, space);
        p.event(0, &[], Some(65), space);
        assert!(p.pending.is_empty());
        p.requires_key = false;
        assert_eq!(p.event(3, &text("prefixbrb"), None, space).action, 0);
        assert_eq!(p.event(3, &text("word\u{2003}brb"), None, space).action, 4);
        assert_eq!(p.result, text("be right back"));
    }
}
