// SPDX-License-Identifier: GPL-2.0-or-later
mod incident;
mod trend;
use incident::{read, valid_id, write, COMPONENTS};
use std::{
    env, fs, io,
    path::Path,
    thread,
    time::{Duration, Instant},
};

fn own_group() -> io::Result<String> {
    fs::read_to_string("/proc/self/cgroup")?
        .lines()
        .find_map(|line| line.strip_prefix("0::/").map(str::to_owned))
        .ok_or(io::ErrorKind::NotFound.into())
}

fn observe(component: &str, trend: &mut trend::Trend) -> io::Result<()> {
    let Some(active) = read(component, "active") else {
        return Ok(());
    };
    let Some((id, group)) = active.split_once('\n') else {
        return Ok(());
    };
    if !valid_id(id) {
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
    if read(component, "active").as_deref() != Some(&active) {
        return Ok(());
    }
    let warning = (exceeded || above) && read(component, "warning").as_deref() != Some(id);
    if warning {
        write(component, "warning", id)?;
        eprintln!(
            "<3>FLLM memory warning component={component} invocation={id} current={} high={}",
            current.trim(),
            limit.trim()
        );
    }
    if let Ok(charge) = current.trim().parse::<u64>() {
        if let Some(sample) = trend.observe(id, charge, Instant::now(), warning) {
            let stat = fs::read_to_string(path.join("memory.stat")).unwrap_or_default();
            if read(component, "active").as_deref() == Some(&active) {
                eprintln!("FLLM_MEMORY_TREND v=1 component={component} invocation={id} reason={} interval_s={} current_bytes={charge} min_bytes={} max_bytes={} {}",
                    sample.reason, sample.elapsed_s, sample.low, sample.high, trend::breakdown(&stat));
            }
        }
    }
    Ok(())
}

fn main() -> io::Result<()> {
    let mut args = env::args().skip(1);
    let action = args.next().unwrap_or_default();
    if action == "watch" {
        let mut errors = [false; 2];
        let mut trends = COMPONENTS.map(|_| trend::Trend::new(Instant::now()));
        loop {
            for (i, component) in COMPONENTS.iter().enumerate() {
                let result = observe(component, &mut trends[i]);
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
