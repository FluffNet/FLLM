// SPDX-FileCopyrightText: 2013 Abdurrahman AVCI <abdurrahmanavci@gmail.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Incremental, bounded reader for the unchanged greeter QDataStream protocol.
//! QString data is UTF-16BE with its byte length; numbers are big endian.
use crate::{auth_prompt::Bytes, Text};
use std::sync::atomic::{compiler_fence, Ordering};
const LIMIT: usize = 1024 * 1024;
fn erase<T: Copy + Default>(value: &mut [T]) {
    for v in value {
        unsafe {
            std::ptr::write_volatile(v, T::default());
        }
    }
    compiler_fence(Ordering::SeqCst);
}
#[derive(Default)]
struct Row {
    kind: u32,
    serial: u32,
    number: i64,
    strings: Vec<Vec<u16>>,
}
impl Drop for Row {
    fn drop(&mut self) {
        for s in &mut self.strings {
            erase(s);
        }
    }
}
pub struct Channel {
    from_daemon: bool,
    bytes: Vec<u8>,
    row: Row,
    failed: bool,
}
#[derive(Debug)]
enum Decode {
    Incomplete,
    Invalid,
}
struct Cursor<'a> {
    bytes: &'a [u8],
    at: usize,
}
impl<'a> Cursor<'a> {
    fn take(&mut self, n: usize) -> Result<&'a [u8], Decode> {
        let end = self.at.checked_add(n).ok_or(Decode::Invalid)?;
        if end > LIMIT {
            return Err(Decode::Invalid);
        }
        let result = self.bytes.get(self.at..end).ok_or(Decode::Incomplete)?;
        self.at = end;
        Ok(result)
    }
    fn u32(&mut self) -> Result<u32, Decode> {
        Ok(u32::from_be_bytes(self.take(4)?.try_into().unwrap()))
    }
    fn string(&mut self) -> Result<&'a [u8], Decode> {
        let n = self.u32()?;
        if n == u32::MAX {
            return Ok(&[]);
        }
        // Extended Qt lengths cannot fit the existing per-message bound.
        if n == u32::MAX - 1 || n % 2 != 0 {
            return Err(Decode::Invalid);
        }
        self.take(n as usize)
    }
}
impl Channel {
    fn new(from_daemon: bool) -> Self {
        Self {
            from_daemon,
            bytes: Vec::new(),
            row: Row::default(),
            failed: false,
        }
    }
    fn retire(&mut self) {
        self.failed = true;
        erase(&mut self.bytes);
        self.bytes.clear();
        self.row = Row::default();
    }
    fn feed(&mut self, data: &[u8]) -> bool {
        if self.failed
            || self
                .bytes
                .len()
                .checked_add(data.len())
                .is_none_or(|n| n > LIMIT)
        {
            self.retire();
            return false;
        }
        self.bytes.extend_from_slice(data);
        true
    }
    fn decode(&self) -> Result<(Row, usize), Decode> {
        let mut c = Cursor {
            bytes: &self.bytes,
            at: 0,
        };
        let kind = c.u32()?;
        let mut serial = 0;
        let mut number = 0;
        let mut strings = Vec::new();
        if self.from_daemon {
            match kind {
                0 | 1 => {}
                2 | 5 => strings.push(c.string()?),
                3 => {
                    serial = c.u32()?;
                    strings.push(c.string()?);
                }
                4 => {
                    serial = c.u32()?;
                    number = i64::from_be_bytes(c.take(8)?.try_into().unwrap());
                }
                _ => return Err(Decode::Invalid),
            }
        } else {
            match kind {
                0 => {}
                1 => {
                    strings.push(c.string()?);
                    strings.push(c.string()?);
                    number = c.u32()? as i64;
                    strings.push(c.string()?);
                }
                2 | 3 => {
                    serial = c.u32()?;
                    strings.push(c.string()?);
                }
                4 => strings.push(c.string()?),
                _ => return Err(Decode::Invalid),
            }
        }
        let strings = strings
            .into_iter()
            .map(|s| {
                s.chunks_exact(2)
                    .map(|v| u16::from_be_bytes([v[0], v[1]]))
                    .collect()
            })
            .collect();
        Ok((
            Row {
                kind,
                serial,
                number,
                strings,
            },
            c.at,
        ))
    }
    fn next(&mut self) -> i32 {
        self.row = Row::default();
        if self.failed {
            return -1;
        }
        match self.decode() {
            Err(Decode::Incomplete) => 0,
            Err(Decode::Invalid) => {
                self.retire();
                -1
            }
            Ok((row, n)) => {
                self.row = row;
                let remain = self.bytes.len() - n;
                self.bytes.copy_within(n.., 0);
                erase(&mut self.bytes[remain..]);
                self.bytes.truncate(remain);
                self.row.kind as i32 + 1
            }
        }
    }
}
impl Drop for Channel {
    fn drop(&mut self) {
        erase(&mut self.bytes);
    }
}
#[no_mangle]
pub extern "C" fn fllm_greeter_wire_new(from_daemon: bool) -> *mut Channel {
    Box::into_raw(Box::new(Channel::new(from_daemon)))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_wire_free(p: *mut Channel) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_wire_feed(p: &mut Channel, b: Bytes) -> bool {
    if b.len > LIMIT || (b.len > 0 && b.data.is_null()) {
        p.retire();
        return false;
    }
    p.feed(if b.len == 0 {
        &[]
    } else {
        std::slice::from_raw_parts(b.data, b.len)
    })
}
#[no_mangle]
pub extern "C" fn fllm_greeter_wire_next(p: &mut Channel) -> i32 {
    p.next()
}
#[no_mangle]
pub extern "C" fn fllm_greeter_wire_text(p: &Channel, field: usize) -> Text {
    Text::view(p.row.strings.get(field).map(Vec::as_slice).unwrap_or(&[]))
}
#[no_mangle]
pub extern "C" fn fllm_greeter_wire_number(p: &Channel, field: u32) -> i64 {
    if field == 0 {
        p.row.serial as i64
    } else {
        p.row.number
    }
}
#[no_mangle]
pub extern "C" fn fllm_greeter_wire_room(p: &Channel) -> usize {
    if p.failed {
        0
    } else {
        LIMIT - p.bytes.len()
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    fn text(b: &mut Vec<u8>, s: &str) {
        let v: Vec<_> = s.encode_utf16().collect();
        b.extend((v.len() as u32 * 2).to_be_bytes());
        for u in v {
            b.extend(u.to_be_bytes());
        }
    }
    #[test]
    fn fragmented_login_keeps_original_unicode_password_and_session() {
        let mut b = 1u32.to_be_bytes().to_vec();
        text(&mut b, "שאי");
        text(&mut b, "dummy 🐱 א");
        b.extend(1u32.to_be_bytes());
        text(&mut b, "plasma.desktop");
        for split in 0..b.len() {
            let mut c = Channel::new(false);
            assert!(c.feed(&b[..split]));
            assert_eq!(c.next(), 0);
            assert!(c.row.strings.is_empty());
            assert!(c.feed(&b[split..]));
            assert_eq!(c.next(), 2);
            assert_eq!(String::from_utf16(&c.row.strings[1]).unwrap(), "dummy 🐱 א");
            assert_eq!(c.row.number, 1);
            assert_eq!(c.next(), 0);
        }
    }
    #[test]
    fn coalesced_errors_lockout_serials_and_acknowledgements_remain_distinct() {
        let mut b = 5u32.to_be_bytes().to_vec();
        text(&mut b, "Raw error 64\nשגיאה");
        b.extend(4u32.to_be_bytes());
        b.extend(777u32.to_be_bytes());
        b.extend((-2i64).to_be_bytes());
        b.extend(0u32.to_be_bytes());
        let mut c = Channel::new(true);
        assert!(c.feed(&b));
        assert_eq!(c.next(), 6);
        assert_eq!(c.next(), 5);
        assert_eq!(c.row.serial, 777);
        assert_eq!(c.row.number, -2);
        assert_eq!(c.next(), 1);
        assert_eq!(c.next(), 0);
    }
    #[test]
    fn oversized_odd_unknown_and_extended_input_retire_without_body_allocation() {
        for length in [u32::MAX - 1, 3, LIMIT as u32 + 2] {
            let mut c = Channel::new(false);
            let mut b = 4u32.to_be_bytes().to_vec();
            b.extend(length.to_be_bytes());
            assert!(c.feed(&b));
            assert_eq!(c.next(), -1);
            assert!(c.bytes.capacity() < 100);
            assert!(!c.feed(&0u32.to_be_bytes()));
        }
        let mut c = Channel::new(false);
        assert!(c.feed(&99u32.to_be_bytes()));
        assert_eq!(c.next(), -1);
    }
    #[test]
    fn repeated_messages_do_not_retain_prior_credentials_or_accumulate_storage() {
        let mut c = Channel::new(false);
        let mut b = 1u32.to_be_bytes().to_vec();
        text(&mut b, "user");
        text(&mut b, "dummy password");
        b.extend(0u32.to_be_bytes());
        text(&mut b, "x.desktop");
        for _ in 0..100_000 {
            assert!(c.feed(&b));
            assert_eq!(c.next(), 2);
            assert!(c.bytes.is_empty());
            assert_eq!(c.next(), 0);
            assert!(c.row.strings.is_empty());
        }
        assert!(c.bytes.capacity() < 1024);
    }
}
