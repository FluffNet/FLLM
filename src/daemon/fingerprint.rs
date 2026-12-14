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

#[link(name = "systemd")]
unsafe extern "C" {
    fn sd_seat_get_active(seat: *const c_char, session: *mut *mut c_char, uid: *mut u32) -> c_int;
    fn sd_session_get_vt(session: *const c_char, vt: *mut u32) -> c_int;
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

#[cfg(test)]
mod tests {
    use super::*;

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
