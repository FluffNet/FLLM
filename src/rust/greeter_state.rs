// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Greeter keyboard policy. Qt supplies parsed profile fields and delivers
//! signals; sender generations, readiness and compose lifetime stay together.
use crate::{greeter_keys::*, Text};
use std::time::{Duration, Instant};
pub struct GreeterState {
    enabled: bool,
    ready: bool,
    visible: bool,
    requested: bool,
    serial: u32,
    active: u32,
    revision: u32,
    sender: Vec<u16>,
    profile: Vec<u16>,
    display: Vec<u16>,
    names: Vec<Vec<u16>>,
    layouts: Vec<Vec<u16>>,
    keys: Option<Box<GreeterKeys>>,
    activity: Option<Instant>,
}
#[repr(C)]
pub struct Profile {
    sender: Text,
    json: Text,
    layout: Text,
    variant: Text,
    model: Text,
    options: Text,
    names: *const Text,
    name_count: usize,
    serial: u32,
    active: u32,
    ready: bool,
    from_bus: bool,
}
impl GreeterState {
    fn new(enabled: bool) -> Self {
        let keys = if enabled {
            unsafe { fllm_greeter_keys_new().as_mut().map(|p| Box::from_raw(p)) }
        } else {
            None
        };
        Self {
            enabled,
            ready: false,
            visible: false,
            requested: false,
            serial: 0,
            active: 0,
            revision: 0,
            sender: Vec::new(),
            profile: Vec::new(),
            display: Vec::new(),
            names: Vec::new(),
            layouts: Vec::new(),
            keys,
            activity: None,
        }
    }
    unsafe fn profile(&mut self, input: &Profile) -> u32 {
        let sender = input.sender.copy();
        if input.from_bus && sender != self.sender {
            self.sender = sender;
            self.serial = 0;
        }
        if !self.enabled
            || self.keys.is_none()
            || input.serial < self.serial
            || input.json.len > 16384
        {
            return 0;
        }
        let json = input.json.copy();
        let reset =
            !input.ready || !self.ready || json != self.profile || input.active != self.active;
        self.serial = input.serial;
        self.ready = false;
        let keys = self.keys.as_mut().unwrap();
        if !input.ready {
            fllm_greeter_keys_cancel(keys);
            self.revision = self.revision.wrapping_add(1);
            return 3;
        }
        let mut flags = 2;
        if json != self.profile {
            if input.name_count > 16384 || (input.name_count != 0 && input.names.is_null()) {
                return flags;
            }
            if !fllm_greeter_keys_load(
                keys,
                input.layout,
                input.variant,
                input.model,
                input.options,
                input.active,
            ) {
                return flags;
            }
            self.names = if input.name_count == 0 {
                Vec::new()
            } else {
                std::slice::from_raw_parts(input.names, input.name_count)
                    .iter()
                    .map(|s| s.copy())
                    .collect()
            };
            self.layouts = input
                .layout
                .copy()
                .split(|c| *c == b',' as u16)
                .map(|s| s.to_vec())
                .collect();
            self.profile = json;
            flags |= 4;
        }
        if !fllm_greeter_keys_active(keys, input.active) {
            return flags;
        }
        self.active = input.active;
        if reset {
            fllm_greeter_keys_cancel(keys);
        }
        self.ready = true;
        self.revision = self.revision.wrapping_add(1);
        flags | 1
    }
}
#[no_mangle]
pub extern "C" fn fllm_greeter_state_new(enabled: bool) -> *mut GreeterState {
    Box::into_raw(Box::new(GreeterState::new(enabled)))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_state_free(p: *mut GreeterState) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_profile(p: &mut GreeterState, input: &Profile) -> u32 {
    p.profile(input)
}
#[no_mangle]
pub extern "C" fn fllm_greeter_value(p: &GreeterState, field: u32) -> u32 {
    match field {
        0 => p.active,
        1 => p.revision,
        2 => {
            if p.ready {
                p.names.len() as u32
            } else {
                0
            }
        }
        3 => p.enabled as u32,
        4 => p.ready as u32,
        5 => p.requested as u32,
        6 => (p.visible && p.requested) as u32,
        _ => 0,
    }
}
#[no_mangle]
pub extern "C" fn fllm_greeter_text(p: &GreeterState, field: u32, index: usize) -> Text {
    Text::view(match field {
        0 => &p.display,
        1 => p.layouts.get(p.active as usize).map_or(&[], Vec::as_slice),
        2 => p.names.get(p.active as usize).map_or(&[], Vec::as_slice),
        3 => p.names.get(index).map_or(&[], Vec::as_slice),
        _ => &[],
    })
}
// Setter result bits: accepted=1, requested changed=2, visible notification=4,
// display changed=8. An explicit hide retires the outstanding panel request.
#[no_mangle]
pub extern "C" fn fllm_greeter_visible(p: &mut GreeterState, visible: bool) -> u32 {
    if p.visible == visible {
        return 0;
    }
    p.visible = visible;
    let mut bits = 4;
    if !visible && p.requested {
        p.requested = false;
        bits |= 2;
    }
    bits
}
#[no_mangle]
pub extern "C" fn fllm_greeter_request_panel(p: &mut GreeterState, requested: bool) -> u32 {
    if !p.enabled {
        return 0;
    }
    let bits = 5 | if p.requested != requested { 2 } else { 0 };
    p.requested = requested;
    bits
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_display(p: &mut GreeterState, name: Text) -> u32 {
    if !p.enabled || name.len > 128 {
        return 0;
    }
    let name = name.copy();
    if name.contains(&0) {
        return 0;
    }
    let bits = 5 | if name != p.display { 8 } else { 0 };
    p.display = name;
    bits
}
#[no_mangle]
pub extern "C" fn fllm_greeter_activity(p: &mut GreeterState, kind: u32) -> bool {
    if !p.requested || kind == 0 {
        return false;
    }
    let now = Instant::now();
    if kind == 1
        || (kind == 2
            && p.activity
                .is_none_or(|last| now.duration_since(last) >= Duration::from_millis(150)))
    {
        p.activity = Some(now);
        true
    } else {
        false
    }
}
#[no_mangle]
pub extern "C" fn fllm_greeter_can_switch(p: &GreeterState, index: u32) -> bool {
    p.ready && (index as usize) < p.names.len()
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_code(p: &GreeterState, name: Text) -> i32 {
    p.keys
        .as_ref()
        .map_or(0, |keys| fllm_greeter_keys_code(keys, name))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_label(p: &mut GreeterState, name: Text, shift: bool) -> Text {
    if !p.ready {
        return Text::view(&[]);
    }
    p.keys.as_mut().map_or(Text::view(&[]), |keys| {
        fllm_greeter_keys_label(keys, name, p.active, shift)
    })
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_type(p: &mut GreeterState, code: i32, shift: bool) -> Text {
    if !p.ready {
        return Text::view(&[]);
    }
    p.keys.as_mut().map_or(Text::view(&[]), |keys| {
        fllm_greeter_keys_type(keys, code, p.active, shift)
    })
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_cancel(p: &mut GreeterState) -> bool {
    p.keys
        .as_mut()
        .is_some_and(|keys| fllm_greeter_keys_cancel(keys))
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn explicit_hide_and_motion_coalescing_keep_idle_behavior() {
        let mut p = GreeterState::new(false); // no native resources needed for panel policy
        assert_eq!(fllm_greeter_request_panel(&mut p, true), 0);
        p.enabled = true;
        assert!(!fllm_greeter_activity(&mut p, 1));
        assert_eq!(fllm_greeter_request_panel(&mut p, true), 7);
        assert!(fllm_greeter_activity(&mut p, 1));
        assert!(fllm_greeter_activity(&mut p, 1));
        assert!(!fllm_greeter_activity(&mut p, 2));
        assert_eq!(fllm_greeter_visible(&mut p, true), 4);
        assert_eq!(fllm_greeter_visible(&mut p, false), 6);
        assert!(!p.requested);
        assert!(!fllm_greeter_activity(&mut p, 1));
    }
    #[test]
    fn sender_generation_restarts_serial_but_invalid_profile_never_becomes_ready() {
        unsafe {
            let mut p = GreeterState::new(true);
            assert!(p.keys.is_some());
            let us: Vec<_> = "us".encode_utf16().collect();
            let json = vec![123, 125];
            let owner = vec![49];
            let replacement = vec![50];
            let mut input = Profile {
                sender: Text::view(&owner),
                json: Text::view(&json),
                layout: Text::view(&us),
                variant: Text::view(&[]),
                model: Text::view(&[]),
                options: Text::view(&[]),
                names: ptr::null(),
                name_count: 0,
                serial: 10,
                active: 0,
                ready: true,
                from_bus: true,
            };
            assert_eq!(p.profile(&input), 7);
            assert!(p.ready);
            input.serial = 9;
            assert_eq!(p.profile(&input), 0);
            assert!(p.ready);
            input.sender = Text::view(&replacement);
            input.active = 99;
            assert_eq!(p.profile(&input), 2);
            assert!(!p.ready);
            assert_eq!(p.serial, 9);
            input.serial = 10;
            input.active = 0;
            assert_eq!(p.profile(&input), 3);
            assert!(p.ready);
            input.ready = false;
            assert_eq!(p.profile(&input), 3);
            assert!(!p.ready);
        }
    }
    use std::ptr;
}
