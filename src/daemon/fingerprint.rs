// SPDX-License-Identifier: GPL-2.0-or-later
use std::{
    ffi::{c_char, c_int, c_void},
    fs,
    io::ErrorKind,
    path::Path,
    ptr,
};

const LOGIN: &str = include_str!("../../data/pam/arch/plasmalogin");
const FINGERPRINT: &str = include_str!("../../data/pam/arch/plasmalogin-fingerprint");
const SYSTEM_LOGIN: &str = "
auth required pam_shells.so
auth requisite pam_nologin.so
auth include system-auth";
const SYSTEM_AUTH: &str = "
auth required pam_faillock.so preauth
-auth [success=2 default=ignore] pam_systemd_home.so
auth [success=1 default=bad] pam_unix.so try_first_pass nullok
auth [default=die] pam_faillock.so authfail
auth optional pam_permit.so
auth required pam_env.so
auth required pam_faillock.so authsucc";
const FNRDP_WALLET: &str = "auth optional pam_fnrdp_wallet.so";

fn effective_pam(local: &Path, vendor: &Path, service: &str) -> Option<String> {
    let path = local.join(service);
    match fs::symlink_metadata(&path) {
        Ok(_) => fs::read_to_string(path).ok(),
        Err(error) if error.kind() == ErrorKind::NotFound => {
            fs::read_to_string(vendor.join(service)).ok()
        }
        Err(_) => None,
    }
}

fn rules(contents: &str) -> Vec<String> {
    contents
        .lines()
        .map(|line| {
            line.split('#')
                .next()
                .unwrap_or_default()
                .split_ascii_whitespace()
                .collect::<Vec<_>>()
                .join(" ")
        })
        .filter(|line| !line.is_empty())
        .collect()
}

fn known_auth(contents: &str, expected: &str, allow_fnrdp_wallet: bool) -> bool {
    let auth: Vec<_> = rules(contents)
        .into_iter()
        .filter(|line| line.starts_with("auth ") || line.starts_with("-auth "))
        .filter(|line| !allow_fnrdp_wallet || line != FNRDP_WALLET)
        .collect();
    // PAM includes and control flags are ordered. Reject directives we don't
    // model rather than treating a customized auth stack as password-equivalent.
    auth == rules(expected)
        && rules(contents).iter().all(|line| {
            matches!(
                line.split_ascii_whitespace()
                    .next()
                    .unwrap_or_default()
                    .trim_start_matches('-'),
                "auth" | "account" | "password" | "session"
            ) && !line.ends_with('\\')
        })
}

fn supported_policy(local: &Path, vendor: &Path) -> bool {
    let read = |name| effective_pam(local, vendor, name);
    read("plasmalogin-fingerprint").is_some_and(|file| rules(&file) == rules(FINGERPRINT))
        && read("plasmalogin").is_some_and(|file| {
            let auth = rules(LOGIN)
                .into_iter()
                .filter(|line| line.starts_with("auth ") || line.starts_with("-auth "))
                .collect::<Vec<_>>()
                .join("\n");
            known_auth(&file, &auth, false)
        })
        && read("system-login").is_some_and(|file| known_auth(&file, SYSTEM_LOGIN, true))
        && read("system-auth").is_some_and(|file| known_auth(&file, SYSTEM_AUTH, false))
}

#[no_mangle]
extern "C" fn fllm_fingerprint_policy_supported() -> bool {
    supported_policy(Path::new("/etc/pam.d"), Path::new("/usr/lib/pam.d"))
}

// A locker can still own fprintd's claim as the greeter regains the VT.
// Releasing a claim is not a hotplug event. Bound discovery attempts so
// persistently unavailable PAM services do not spin up helpers forever.
// Ordinary scan failures and PAM timeouts have their own renewal path.
#[no_mangle]
extern "C" fn fllm_fingerprint_reprobe_ms(
    attempts: &mut u8,
    unavailable: bool,
    prompted: bool,
) -> c_int {
    const DELAYS_MS: [c_int; 4] = [500, 1500, 4000, 10000];
    if !unavailable || prompted {
        *attempts = 0;
        return 0;
    }
    let Some(&delay) = DELAYS_MS.get(usize::from(*attempts)) else {
        return 0;
    };
    *attempts += 1;
    delay
}

#[link(name = "systemd")]
unsafe extern "C" {
    fn sd_seat_get_active(seat: *const c_char, session: *mut *mut c_char, uid: *mut u32) -> c_int;
    fn sd_session_get_vt(session: *const c_char, vt: *mut u32) -> c_int;
    fn sd_device_monitor_new(monitor: *mut *mut c_void) -> c_int;
    fn sd_device_monitor_unref(monitor: *mut c_void) -> *mut c_void;
    fn sd_device_monitor_filter_add_match_subsystem_devtype(
        monitor: *mut c_void,
        subsystem: *const c_char,
        devtype: *const c_char,
    ) -> c_int;
    fn sd_device_monitor_filter_update(monitor: *mut c_void) -> c_int;
    fn sd_device_monitor_get_fd(monitor: *mut c_void) -> c_int;
    fn sd_device_monitor_receive(monitor: *mut c_void, device: *mut *mut c_void) -> c_int;
    fn sd_device_get_action(device: *mut c_void, action: *mut i64) -> c_int;
    fn sd_device_unref(device: *mut c_void) -> *mut c_void;
}
unsafe extern "C" {
    fn free(value: *mut c_void);
}

#[no_mangle]
unsafe extern "C" fn fllm_fingerprint_active_vt(seat: *const c_char, vt: u32) -> bool {
    if vt == 0 {
        return false;
    }
    let mut session = ptr::null_mut();
    if unsafe { sd_seat_get_active(seat, &mut session, ptr::null_mut()) } < 0 || session.is_null() {
        return false;
    }
    let mut active_vt = 0;
    let result = unsafe { sd_session_get_vt(session, &mut active_vt) };
    unsafe { free(session.cast()) };
    result >= 0 && active_vt == vt
}

#[no_mangle]
unsafe extern "C" fn fllm_fingerprint_monitor_start(result: *mut *mut c_void) -> c_int {
    let mut monitor = ptr::null_mut();
    let status = unsafe { sd_device_monitor_new(&mut monitor) };
    if status < 0 {
        return status;
    }
    let filters = [
        (c"usb".as_ptr(), c"usb_device".as_ptr()),
        (c"spidev".as_ptr(), ptr::null()),
        (c"hidraw".as_ptr(), ptr::null()),
    ];
    let fd = (|| {
        for (subsystem, devtype) in filters {
            let status = unsafe {
                sd_device_monitor_filter_add_match_subsystem_devtype(monitor, subsystem, devtype)
            };
            if status < 0 {
                return status;
            }
        }
        let status = unsafe { sd_device_monitor_filter_update(monitor) };
        if status < 0 {
            return status;
        }
        unsafe { sd_device_monitor_get_fd(monitor) }
    })();
    if fd < 0 {
        unsafe { sd_device_monitor_unref(monitor) };
    } else {
        unsafe { *result = monitor };
    }
    fd
}

#[no_mangle]
unsafe extern "C" fn fllm_fingerprint_monitor_has_arrivals(monitor: *mut c_void) -> bool {
    const ADD: i64 = 0;
    const ONLINE: i64 = 4;
    const BIND: i64 = 6;
    let mut arrived = false;
    let mut device = ptr::null_mut();
    while unsafe { sd_device_monitor_receive(monitor, &mut device) } > 0 {
        let mut action = -1;
        if unsafe { sd_device_get_action(device, &mut action) } >= 0 {
            arrived |= matches!(action, ADD | ONLINE | BIND);
        }
        unsafe { sd_device_unref(device) };
    }
    arrived
}

#[no_mangle]
unsafe extern "C" fn fllm_fingerprint_monitor_stop(monitor: *mut c_void) {
    unsafe { sd_device_monitor_unref(monitor) };
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn busy_reader_retries_are_bounded_and_independent_of_scan_retries() {
        let mut attempts = 0;
        for delay in [500, 1500, 4000, 10000, 0, 0] {
            assert_eq!(
                fllm_fingerprint_reprobe_ms(&mut attempts, true, false),
                delay
            );
        }
        assert_eq!(fllm_fingerprint_reprobe_ms(&mut attempts, true, true), 0);
        assert_eq!(fllm_fingerprint_reprobe_ms(&mut attempts, true, false), 500);
        assert_eq!(fllm_fingerprint_reprobe_ms(&mut attempts, false, false), 0);
        assert_eq!(attempts, 0);
    }

    #[test]
    fn rejects_additional_authentication_rules() {
        assert!(known_auth(SYSTEM_AUTH, SYSTEM_AUTH, false));
        assert!(!known_auth(
            &format!("{SYSTEM_AUTH}\nauth required pam_u2f.so"),
            SYSTEM_AUTH,
            false
        ));
        assert!(!known_auth(
            &SYSTEM_AUTH.replace("required pam_faillock.so preauth", "optional pam_faillock.so preauth"),
            SYSTEM_AUTH,
            false
        ));
        assert!(known_auth(
            &format!("{SYSTEM_LOGIN}\n{FNRDP_WALLET} # password wallet only"),
            SYSTEM_LOGIN,
            true
        ));
    }
}
