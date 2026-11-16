// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright FluffNet LLC, 2026.
use std::ffi::{c_char, CStr};

// Transport fields: name, uid, seat, class, type, remote, state, service,
// VT, leader, monotonic session birth, id. Fail closed on malformed metadata.
fn candidate(row: &str, user: &str, uid: u32, seat: &str, kind: &str) -> i32 {
    let f: Vec<_> = row.split('\t').collect();
    if f.len() != 12 {
        return -1;
    }
    if f[0] != user
        || f[2] != seat
        || !matches!(f[3], "user" | "user-early")
        || !matches!(f[4], "wayland" | "x11")
        || f[6] == "closing"
    {
        return 0;
    }
    if f[1].parse::<u32>() != Ok(uid)
        || f[4] != kind
        || f[5] != "0"
        || !matches!(f[6], "online" | "active")
        || !matches!(f[7], "plasmalogin" | "fnrdp-host-session")
        || f[8..11]
            .iter()
            .any(|v| v.parse::<u64>().ok().filter(|n| *n > 0).is_none())
        || f[11].is_empty()
    {
        return -1;
    }
    1
}
#[no_mangle]
pub unsafe extern "C" fn fllm_reuse_candidate(
    row: *const c_char,
    user: *const c_char,
    uid: u32,
    seat: *const c_char,
    kind: *const c_char,
) -> i32 {
    let decode = |p| unsafe { CStr::from_ptr(p).to_str().ok() };
    match (decode(row), decode(user), decode(seat), decode(kind)) {
        (Some(r), Some(u), Some(s), Some(k)) => candidate(r, u, uid, s, k),
        _ => -1,
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    const ROW: &str =
        "shy\t1000\tseat0\tuser\twayland\t0\tonline\tfnrdp-host-session\t8\t2564\t12345\t4";
    #[test]
    fn accepts_existing_local_and_fnrdp() {
        for service in ["fnrdp-host-session", "plasmalogin"] {
            assert_eq!(
                candidate(
                    &ROW.replace("fnrdp-host-session", service),
                    "shy",
                    1000,
                    "seat0",
                    "wayland"
                ),
                1
            );
        }
    }
    #[test]
    fn rejects_wrong_identity_and_unsupported() {
        for row in [
            ROW.replace("1000", "1001"),
            ROW.replace("\t0\t", "\t1\t"),
            ROW.replace("fnrdp-host-session", "ssh"),
            ROW.replace("12345", "0"),
            ROW.replace("\t8\t", "\t0\t"),
        ] {
            assert_eq!(candidate(&row, "shy", 1000, "seat0", "wayland"), -1);
        }
    }
    #[test]
    fn ignores_unrelated_and_closed() {
        for row in [
            ROW.replace("shy", "other"),
            ROW.replace("seat0", "seat1"),
            ROW.replace("online", "closing"),
        ] {
            assert_eq!(candidate(&row, "shy", 1000, "seat0", "wayland"), 0);
        }
    }
    #[test]
    fn active_allowed_but_different_desktop_type_refused() {
        assert_eq!(
            candidate(
                &ROW.replace("online", "active"),
                "shy",
                1000,
                "seat0",
                "wayland"
            ),
            1
        );
        assert_eq!(candidate(ROW, "shy", 1000, "seat0", "x11"), -1);
    }
}

// Only a completed, authenticated activation suppresses greeter recreation.
#[no_mangle]
pub extern "C" fn fllm_reuse_cleanup(selected: bool, activated: bool) -> i32 {
    if activated {
        1
    } else if selected {
        0
    } else {
        2
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_reuse_same(original: *const c_char, current: *const c_char) -> bool {
    let a = unsafe { CStr::from_ptr(original) }.to_bytes();
    let b = unsafe { CStr::from_ptr(current) }.to_bytes();
    !a.is_empty() && a == b
}
#[cfg(test)]
mod continuation_tests {
    use super::*;
    use std::ffi::CString;
    #[test]
    fn cleanup_does_not_restart_over_activated_desktop() {
        assert_eq!(fllm_reuse_cleanup(true, true), 1);
        assert_eq!(fllm_reuse_cleanup(true, false), 0); // failed password or stale target keeps greeter
        assert_eq!(fllm_reuse_cleanup(false, false), 2);
    }
    #[test]
    fn refuses_changed_or_missing_pin() {
        let original =
            CString::new("uid1000/seat0/session4/vt8/leader2564/birth12345/logind-owner1").unwrap();
        assert!(unsafe { fllm_reuse_same(original.as_ptr(), original.as_ptr()) });
        for part in [
            "1000", "seat0", "session4", "vt8", "2564", "12345", "owner1",
        ] {
            let changed =
                CString::new(original.to_str().unwrap().replace(part, "changed")).unwrap();
            assert!(!unsafe { fllm_reuse_same(original.as_ptr(), changed.as_ptr()) });
        }
        let empty = CString::new("").unwrap();
        assert!(!unsafe { fllm_reuse_same(empty.as_ptr(), empty.as_ptr()) });
    }
}
