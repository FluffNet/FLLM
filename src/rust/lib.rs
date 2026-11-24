// SPDX-License-Identifier: GPL-2.0-or-later
//! Application policy and owned state. Qt adapters copy borrowed UTF-16 views
//! immediately; no Rust-owned pointer may be retained across a mutation/free.
mod auth_prompt;
mod auth_request;
mod compose;
mod emoji;
mod greeter_keys;
mod greeter_state;
mod keyboard;
mod layout_profile;
#[cfg(target_os = "linux")]
mod lockout;
#[cfg(not(target_os = "linux"))]
#[no_mangle]
pub extern "C" fn fllm_lockout_read(_user: Text, _policy: Text, _tally: Text) -> i64 {
    // Linux NSS structures and open flags must not be used with another ABI.
    -2
}
mod lockout_state;
mod overlay;
mod pam_responses;
mod physical_keyboard;
mod policy;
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
