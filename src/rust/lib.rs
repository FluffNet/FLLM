// SPDX-License-Identifier: GPL-2.0-or-later
//! Application policy and owned state. Qt adapters copy borrowed UTF-16 views
//! immediately; no Rust-owned pointer may be retained across a mutation/free.
mod auth_prompt;
mod auth_frame;
mod auth_request;
mod auth_run;
#[cfg(target_os = "linux")]
mod auth_options;
mod compose;
mod diacritics;
#[cfg(target_os = "linux")]
mod descriptor;
mod emoji;
mod greeter_keys;
mod greeter_state;
mod greeter_events;
mod greeter_wire;
mod greeter_process;
mod helper_flow;
#[cfg(target_os = "linux")]
mod identity;
#[cfg(target_os = "linux")]
mod session_environment;
#[cfg(target_os = "linux")]
mod greeter_startup;
#[cfg(target_os = "linux")]
mod settings_files;
#[cfg(target_os = "linux")]
mod settings_sources;
#[cfg(target_os = "linux")]
mod virtual_terminal;
#[cfg(target_os = "linux")]
mod session_launch;
mod input_context;
mod input_policy;
mod keyboard;
mod keyboard_controller;
mod keyboard_runtime;
mod keyboard_settings;
mod layout_profile;
#[cfg(target_os = "linux")]
mod lockout;
#[cfg(target_os = "linux")]
mod user_files;
#[cfg(target_os = "linux")]
mod users;
#[cfg(not(target_os = "linux"))]
#[no_mangle]
pub extern "C" fn fllm_lockout_read(_user: Text, _policy: Text, _tally: Text) -> i64 {
    // Linux NSS structures and open flags must not be used with another ABI.
    -2
}
mod lockout_state;
mod overlay;
mod pam_responses;
mod pam_conversation;
mod physical_keyboard;
mod policy;
mod preferences;
mod settings_catalog;
mod settings_state;
mod sessions;
mod session_definition;
mod seats;
mod daemon_policy;
mod display_inventory;
mod text_trigger;
mod config_sources;
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Text {
    pub data: *const u16,
    pub len: usize,
}
impl Text {
    // Internal ABI: Qt owns the readable aligned span for this call only.
    unsafe fn copy(self) -> Vec<u16> {
        if self.len == 0 {
            return Vec::new();
        }
        assert!(!self.data.is_null());
        std::slice::from_raw_parts(self.data, self.len).to_vec()
    }
    fn view(s: &[u16]) -> Self {
        Self {
            data: s.as_ptr(),
            len: s.len(),
        }
    }
}

#[cfg(target_os = "linux")]
mod daemon_runtime;
