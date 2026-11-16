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
