// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright FluffNet LLC, 2027.
use std::{
    ffi::{c_char, CStr},
    fs,
    io::{self, Read, Write},
    os::unix::{
        fs::{FileTypeExt, MetadataExt},
        net::UnixStream,
    },
    path::Path,
    time::Duration,
};

// The password PAM hook normally completes takeover before this point.
// FNRDP 2027.1-2 doesn't recognize the fingerprint PAM service. Use its
// same root-only seat broker after authentication and identity validation.
fn take_over(run: &Path, user: &str, uid: u32, seat: &str) -> io::Result<bool> {
    if seat != "seat0" {
        return Ok(false);
    }
    if user.is_empty() || user.contains('/') {
        return Err(io::ErrorKind::InvalidInput.into());
    }
    let marker = run.join(format!("fnrdp-host-{user}/active"));
    match fs::symlink_metadata(&marker) {
        Err(e) if e.kind() == io::ErrorKind::NotFound => return Ok(false),
        Err(e) => return Err(e),
        Ok(m) if m.is_file() && m.uid() == uid => {}
        _ => return Err(io::ErrorKind::PermissionDenied.into()),
    }
    // Match the broker's single-account command grammar exactly.
    if uid < 1000
        || user.len() > 32
        || user.starts_with('-')
        || !user
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b"_-".contains(&b))
    {
        return Err(io::ErrorKind::InvalidInput.into());
    }
    let socket = run.join("fnrdp-seat/control");
    let meta = fs::symlink_metadata(&socket)?;
    if !meta.file_type().is_socket() || meta.uid() != 0 || meta.mode() & 0o077 != 0 {
        return Err(io::ErrorKind::PermissionDenied.into());
    }
    request_takeover(UnixStream::connect(socket)?, user, &marker)?;
    Ok(true)
}

fn request_takeover(mut stream: UnixStream, user: &str, marker: &Path) -> io::Result<()> {
    // The broker waits up to five seconds for the matching RDP worker.
    stream.set_write_timeout(Some(Duration::from_secs(1)))?;
    stream.set_read_timeout(Some(Duration::from_secs(8)))?;
    writeln!(stream, "T {user}")?;
    let mut reply = [0];
    stream.read_exact(&mut reply)?;
    if reply != [1]
        || !matches!(fs::symlink_metadata(marker), Err(e) if e.kind() == io::ErrorKind::NotFound)
    {
        return Err(io::ErrorKind::PermissionDenied.into());
    }
    Ok(())
}

#[no_mangle]
pub unsafe extern "C" fn fllm_reuse_takeover(
    user: *const c_char,
    uid: u32,
    seat: *const c_char,
) -> i32 {
    let (Ok(user), Ok(seat)) = (CStr::from_ptr(user).to_str(), CStr::from_ptr(seat).to_str())
    else {
        return -1;
    };
    match take_over(Path::new("/run"), user, uid, seat) {
        Ok(requested) => i32::from(requested),
        Err(e) => {
            eprintln!("FLLM: physical desktop takeover failed: {e}");
            -1
        }
    }
}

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
        // logind records how the desktop started, even after an RDP handoff.
        || !matches!(
            f[7],
            "plasmalogin" | "plasmalogin-autologin" | "plasmalogin-fingerprint" | "fnrdp-host-session"
        )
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
    #[test]
    fn broker_must_acknowledge_and_release_remote_control() {
        for (reply, present, success) in [(1, false, true), (0, false, false), (1, true, false)] {
            let (client, mut broker) = UnixStream::pair().unwrap();
            let marker = if present {
                Path::new(".")
            } else {
                Path::new("/dev/null-missing-fllm-test")
            };
            broker.write_all(&[reply]).unwrap();
            assert_eq!(request_takeover(client, "shy", marker).is_ok(), success);
            let mut command = String::new();
            broker.read_to_string(&mut command).unwrap();
            assert_eq!(command, "T shy\n");
        }
    }

    #[test]
    fn local_desktops_need_no_broker() {
        assert!(!take_over(
            Path::new("/dev/null-missing-fllm-test"),
            "shy",
            1000,
            "seat0"
        )
        .unwrap());
        assert!(!take_over(Path::new("/run"), "shy", 1000, "seat1").unwrap());
        assert!(take_over(Path::new("/run"), "../other", 1000, "seat0").is_err());
    }
    const ROW: &str =
        "shy\t1000\tseat0\tuser\twayland\t0\tonline\tfnrdp-host-session\t8\t2564\t12345\t4";
    #[test]
    fn accepts_existing_local_and_fnrdp() {
        for service in [
            "fnrdp-host-session",
            "plasmalogin",
            "plasmalogin-autologin",
            "plasmalogin-fingerprint",
        ] {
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
            ROW.replace("fnrdp-host-session", "plasmalogin-greeter"),
            ROW.replace("fnrdp-host-session", "plasmalogin-unknown"),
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

// Each callback performs a fresh complete inventory read. 1 means precisely
// UnknownObject (a listed object disappeared); all other transport failures are
// terminal. A pin observed in an incomplete pass is never forgotten.
fn scan_inventory(mut read: impl FnMut() -> (i32, String), original: &str) -> i32 {
    let mut retained = original.to_owned();
    let started = std::time::Instant::now();
    for _ in 0..3 {
        let (status, observed) = read();
        if started.elapsed() > std::time::Duration::from_secs(6) {
            return 4;
        }
        if !observed.is_empty() {
            if !retained.is_empty() && retained != observed {
                return 3;
            }
            retained = observed.clone();
        }
        match status {
            0 => {
                return if !retained.is_empty() && observed != retained {
                    3
                } else {
                    0
                }
            }
            1 => continue,
            _ => return 2,
        }
    }
    4
}

#[no_mangle]
pub unsafe extern "C" fn fllm_reuse_scan(
    context: *mut std::ffi::c_void,
    read: unsafe extern "C" fn(*mut std::ffi::c_void, *mut c_char, usize) -> i32,
    original: *const c_char,
) -> i32 {
    if original.is_null() {
        return 2;
    }
    let Ok(original) = CStr::from_ptr(original).to_str() else {
        return 2;
    };
    scan_inventory(
        || {
            let mut pin = [0u8; 4096];
            let status = read(context, pin.as_mut_ptr().cast(), pin.len());
            let Some(end) = pin.iter().position(|b| *b == 0) else {
                return (2, String::new());
            };
            match std::str::from_utf8(&pin[..end]) {
                Ok(pin) => (status, pin.to_owned()),
                Err(_) => (2, String::new()),
            }
        },
        original,
    )
}

#[cfg(test)]
mod inventory_tests {
    use super::*;
    fn run(sequence: &[(i32, &str)], original: &str) -> (i32, usize) {
        let mut n = 0;
        let result = scan_inventory(
            || {
                let row = sequence[n];
                n += 1;
                (row.0, row.1.to_owned())
            },
            original,
        );
        (result, n)
    }
    #[test]
    fn disappearing_helper_restarts_whole_scan_and_keeps_original() {
        assert_eq!(run(&[(1, "desktop5"), (0, "desktop5")], "desktop5"), (0, 2));
        assert_eq!(run(&[(1, ""), (0, "desktop5")], "desktop5"), (0, 2));
        assert_eq!(run(&[(1, "desktop5"), (0, "desktop5")], ""), (0, 2));
    }
    #[test]
    fn original_loss_or_replacement_never_becomes_fresh_login() {
        assert_eq!(run(&[(1, "desktop5"), (0, "")], ""), (3, 2));
        assert_eq!(run(&[(1, ""), (0, "")], "desktop5"), (3, 2));
        assert_eq!(run(&[(1, "desktop5"), (0, "desktop6")], "desktop5"), (3, 2));
        assert_eq!(run(&[(0, "desktop5-new-leader")], "desktop5"), (3, 1));
    }
    #[test]
    fn retries_are_bounded_and_other_failures_stay_errors() {
        assert_eq!(run(&[(1, ""), (1, ""), (1, "")], ""), (4, 3));
        assert_eq!(run(&[(2, "desktop5")], "desktop5"), (2, 1));
        assert_eq!(run(&[(0, "")], ""), (0, 1));
    }
}
