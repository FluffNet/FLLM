// SPDX-License-Identifier: GPL-2.0-or-later
use std::time::Instant;

const STEP: u64 = 32 * 1024 * 1024;

pub struct Trend {
    invocation: String,
    last: u64,
    low: u64,
    high: u64,
    reported: Instant,
}

pub struct Sample {
    pub reason: &'static str,
    pub low: u64,
    pub high: u64,
    pub elapsed_s: u64,
}

impl Trend {
    pub fn new(now: Instant) -> Self {
        Self {
            invocation: String::new(),
            last: 0,
            low: 0,
            high: 0,
            reported: now,
        }
    }

    pub fn observe(
        &mut self,
        id: &str,
        charge: u64,
        now: Instant,
        warning: bool,
    ) -> Option<Sample> {
        let fresh = self.invocation != id;
        if fresh {
            self.invocation = id.to_owned();
            self.reported = now;
            self.low = charge;
            self.high = charge;
        }
        self.low = self.low.min(charge);
        self.high = self.high.max(charge);
        let elapsed_s = now.duration_since(self.reported).as_secs();
        let reason = if warning {
            "warning"
        } else if fresh {
            "baseline"
        } else if elapsed_s >= 30
            && self
                .high
                .abs_diff(self.last)
                .max(self.low.abs_diff(self.last))
                >= STEP
        {
            "change"
        } else if elapsed_s >= 600 {
            "periodic"
        } else {
            return None;
        };
        let sample = Sample {
            reason,
            low: self.low,
            high: self.high,
            elapsed_s,
        };
        self.low = charge;
        self.high = charge;
        self.last = charge;
        self.reported = now;
        Some(sample)
    }
}

pub fn breakdown(stat: &str) -> String {
    let mut fields = Vec::new();
    for name in [
        "anon",
        "file",
        "shmem",
        "kernel",
        "pagetables",
        "slab",
        "sock",
    ] {
        let value = stat.lines().find_map(|line| {
            let (key, number) = line.split_once(' ')?;
            if key == name {
                number.parse::<u64>().ok()
            } else {
                None
            }
        });
        fields.push(format!(
            "{name}_bytes={}",
            value.map_or_else(|| "unknown".into(), |v| v.to_string())
        ));
    }
    fields.join(" ")
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::time::Duration;
    #[test]
    fn spike_idle_restart_and_warning() {
        let start = Instant::now();
        let at = |s| start + Duration::from_secs(s);
        let mut t = Trend::new(start);
        assert_eq!(t.observe("a", 10, start, false).unwrap().reason, "baseline");
        assert!(t.observe("a", STEP + 10, at(2), false).is_none());
        let sample = t.observe("a", 10, at(30), false).unwrap();
        assert_eq!((sample.reason, sample.high), ("change", STEP + 10));
        assert_eq!(
            t.observe("a", 12, at(630), false).unwrap().reason,
            "periodic"
        );
        assert_eq!(t.observe("a", 13, at(631), true).unwrap().reason, "warning");
        let reset = t.observe("b", 5, at(632), false).unwrap();
        assert_eq!(
            (reset.reason, reset.high, reset.elapsed_s),
            ("baseline", 5, 0)
        );
    }
    #[test]
    fn stat_whitelist_preserves_missing_values() {
        let result = breakdown("anon 12\nshmem 0\nslab invalid\nother 456\n");
        assert!(result.contains("anon_bytes=12") && result.contains("shmem_bytes=0"));
        assert!(result.contains("slab_bytes=unknown") && !result.contains("456"));
    }
}
