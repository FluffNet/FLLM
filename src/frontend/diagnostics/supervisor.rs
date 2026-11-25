// SPDX-License-Identifier: GPL-2.0-or-later
mod incident;
use incident::{read, valid_id, write, COMPONENTS};
use std::{env, fs, io, path::Path, thread, time::Duration};

fn own_group() -> io::Result<String> {
    fs::read_to_string("/proc/self/cgroup")?
        .lines()
        .find_map(|line| line.strip_prefix("0::/").map(str::to_owned))
        .ok_or(io::ErrorKind::NotFound.into())
}

fn observe(component: &str) -> io::Result<()> {
    let Some(active) = read(component, "active") else {
        return Ok(());
    };
    let Some((id, group)) = active.split_once('\n') else {
        return Ok(());
    };
    if !valid_id(id) || read(component, "warning").as_deref() == Some(id) {
        return Ok(());
    }
    let path = Path::new("/sys/fs/cgroup").join(group);
    let events = fs::read_to_string(path.join("memory.events.local"))?;
    let exceeded = events.lines().any(|line| {
        line.strip_prefix("high ")
            .and_then(|v| v.parse::<u64>().ok())
            .is_some_and(|n| n > 0)
    });
    let current = fs::read_to_string(path.join("memory.current"))?;
    let limit = fs::read_to_string(path.join("memory.high"))?;
    let above = current
        .trim()
        .parse::<u64>()
        .ok()
        .zip(limit.trim().parse::<u64>().ok())
        .is_some_and(|(charge, high)| charge >= high);
    if (exceeded || above) && read(component, "active").as_deref() == Some(&active) {
        write(component, "warning", id)?;
        eprintln!(
            "<3>FLLM memory warning component={component} invocation={id} current={} high={}",
            current.trim(),
            limit.trim()
        );
    }
    Ok(())
}

fn main() -> io::Result<()> {
    let mut args = env::args().skip(1);
    let action = args.next().unwrap_or_default();
    if action == "watch" {
        let mut errors = [false; 2];
        loop {
            for (i, component) in COMPONENTS.iter().enumerate() {
                let result = observe(component);
                if let Err(e) = &result {
                    if !errors[i] && e.kind() != io::ErrorKind::NotFound {
                        eprintln!("FLLM memory observation unavailable component={component}: {e}");
                    }
                }
                errors[i] = result.is_err();
            }
            thread::sleep(Duration::from_secs(2));
        }
    }
    let component = args
        .next()
        .filter(|s| COMPONENTS.contains(&s.as_str()))
        .ok_or(io::ErrorKind::InvalidInput)?;
    let id = env::var("INVOCATION_ID")
        .ok()
        .filter(|s| valid_id(s))
        .ok_or(io::ErrorKind::InvalidInput)?;
    match action.as_str() {
        "start" => {
            write(&component, "active", &format!("{id}\n{}", own_group()?))?;
            if read(&component, "oom").is_some() {
                eprintln!("FLLM memory recovery component={component} invocation={id} result=process-started");
            }
        }
        "stop" => {
            write(&component, "active", "")?;
            if env::var("SERVICE_RESULT").as_deref() == Ok("oom-kill") {
                write(&component, "oom", &id)?;
                eprintln!(
                    "<3>FLLM memory failure component={component} invocation={id} result=oom-kill"
                );
            }
        }
        _ => return Err(io::ErrorKind::InvalidInput.into()),
    }
    Ok(())
}
