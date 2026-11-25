// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright FluffNet LLC, 2026.
use std::process::{Command, Stdio};
use std::time::{Duration, Instant};

fn sequence(start: bool, mut run: impl FnMut(&[&str]) -> Result<(), String>) -> Result<(), String> {
    // systemctl waits for job completion, unlike the StartUnit/StopUnit replies.
    run(&[
        "stop",
        "plasma-login-wayland.target",
        "plasma-login-kwin_wayland.service",
        "plasma-login.service",
    ])?;
    if start {
        run(&["--job-mode=fail", "start", "plasma-login-wayland.target"])?;
    }
    Ok(())
}

#[no_mangle]
pub extern "C" fn fllm_greeter_lifecycle(start: bool) -> bool {
    let deadline = Instant::now() + Duration::from_secs(if start { 30 } else { 4 });
    let result = sequence(start, |args| {
        let mut child = Command::new("/usr/bin/systemctl")
            .args(["--user", "--no-ask-password"])
            .args(args)
            .stdin(Stdio::null())
            .spawn()
            .map_err(|e| e.to_string())?;
        loop {
            match child.try_wait() {
                Ok(Some(status)) => {
                    return if status.success() {
                        Ok(())
                    } else {
                        Err(format!("systemctl {args:?}: {status}"))
                    }
                }
                Ok(None) if Instant::now() < deadline => {
                    std::thread::sleep(Duration::from_millis(20))
                }
                other => {
                    let _ = child.kill();
                    let _ = child.wait();
                    return Err(format!("systemctl {args:?}: deadline or wait failure: {other:?}; job completion is unknown"));
                }
            }
        }
    });
    if let Err(error) = &result {
        eprintln!("FLLM greeter lifecycle failed: {error}");
    }
    result.is_ok()
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn replacement_waits_for_stop() {
        let mut calls = Vec::new();
        sequence(true, |args| {
            calls.push(args.join(" "));
            Ok(())
        })
        .unwrap();
        assert!(calls[0].starts_with("stop "));
        assert_eq!(
            calls[1],
            "--job-mode=fail start plasma-login-wayland.target"
        );
    }
    #[test]
    fn failed_stop_never_starts() {
        let mut calls = 0;
        assert!(sequence(true, |_| {
            calls += 1;
            Err("stop failed".into())
        })
        .is_err());
        assert_eq!(calls, 1);
    }
    #[test]
    fn failed_start_is_returned() {
        let mut calls = 0;
        assert!(sequence(true, |_| {
            calls += 1;
            if calls == 2 {
                Err("start failed".into())
            } else {
                Ok(())
            }
        })
        .is_err());
    }
    #[test]
    fn shutdown_only_stops() {
        let mut calls = 0;
        sequence(false, |_| {
            calls += 1;
            Ok(())
        })
        .unwrap();
        assert_eq!(calls, 1);
    }
}

// Qt supplies only framework operations, in the fixed order owned here. The
// original stop-job completion boundary above remains mandatory before start.
fn startup(mut phase: impl FnMut(u32) -> i32, mut lifecycle: impl FnMut(bool) -> bool) -> i32 {
    for operation in 0..5 {
        if phase(6) != 0 || phase(operation) != 0 {
            return 1;
        }
    }
    if phase(6) != 0 || !lifecycle(true) {
        return 1;
    }
    if phase(6) == 0 {
        phase(5);
    }
    if lifecycle(false) {
        0
    } else {
        1
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_startup_run(
    context: *mut std::ffi::c_void,
    phase: unsafe extern "C" fn(*mut std::ffi::c_void, u32) -> i32,
) -> i32 {
    startup(
        |op| phase(context, op),
        |start| fllm_greeter_lifecycle(start),
    )
}
#[cfg(test)]
mod startup_tests {
    use super::*;
    use std::cell::RefCell;
    #[test]
    fn original_environment_and_completed_stop_precede_start_and_cleanup() {
        let trace = RefCell::new(Vec::new());
        assert_eq!(
            startup(
                |op| {
                    if op != 6 {
                        trace.borrow_mut().push(op)
                    }
                    0
                },
                |start| {
                    trace.borrow_mut().push(if start { 10 } else { 11 });
                    true
                }
            ),
            0
        );
        assert_eq!(*trace.borrow(), [0, 1, 2, 3, 4, 10, 5, 11]);
    }
    #[test]
    fn preparation_failure_and_cancellation_never_start_units() {
        for fail in 0..5 {
            let mut units = 0;
            assert_eq!(
                startup(
                    |op| i32::from(op == fail),
                    |_| {
                        units += 1;
                        true
                    }
                ),
                1
            );
            assert_eq!(units, 0);
        }
        let mut units = 0;
        assert_eq!(
            startup(
                |op| i32::from(op == 6),
                |_| {
                    units += 1;
                    true
                }
            ),
            1
        );
        assert_eq!(units, 0);
    }
    #[test]
    fn event_loop_failure_still_waits_for_original_cleanup() {
        let mut units = Vec::new();
        assert_eq!(
            startup(
                |op| if op == 5 { -1 } else { 0 },
                |start| {
                    units.push(start);
                    !start || units.len() == 1
                }
            ),
            0
        );
        assert_eq!(units, [true, false]);
        assert_eq!(startup(|_| 0, |start| start), 1);
    }
}
