// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Plasma's installed qCompress/QDataStream emoji dictionary. Both inflation
//! and nested lengths are bounded before allocation, including malformed files.
use crate::Text;
use std::ffi::c_ulong;
use std::io::Read;

const COMPRESSED_MAX: usize = 4 * 1024 * 1024;
const INFLATED_MAX: usize = 8 * 1024 * 1024;
#[link(name = "z")]
unsafe extern "C" {
    fn uncompress(
        dest: *mut u8,
        dest_len: *mut c_ulong,
        source: *const u8,
        source_len: c_ulong,
    ) -> i32;
}
#[derive(Default)]
pub struct Emoji {
    groups: Vec<Vec<u16>>,
}
struct Reader<'a>(&'a [u8]);
impl<'a> Reader<'a> {
    fn take(&mut self, n: usize) -> Option<&'a [u8]> {
        let (head, tail) = self.0.split_at_checked(n)?;
        self.0 = tail;
        Some(head)
    }
    fn number(&mut self) -> Option<u32> {
        Some(u32::from_le_bytes(self.take(4)?.try_into().ok()?))
    }
    fn bytes(&mut self) -> Option<&'a [u8]> {
        let len = self.number()?;
        if len == u32::MAX {
            return Some(&[]);
        } // QDataStream null QByteArray
        self.take(len as usize)
    }
}
fn decode(bytes: &[u8]) -> Option<Emoji> {
    if bytes.len() > INFLATED_MAX {
        return None;
    }
    let mut r = Reader(bytes);
    let count = r.number()?;
    if count > 10_000 {
        return None;
    }
    let mut groups = vec![Vec::new(); 9];
    for _ in 0..count {
        let emoji = r.bytes()?;
        let _description = r.bytes()?;
        let category = r.number()?;
        let keywords = r.number()? as usize;
        if keywords > r.0.len() / 4 {
            return None;
        }
        for _ in 0..keywords {
            r.bytes()?;
        }
        if let Some(index) = [1, 2, 4, 5, 7, 6, 8, 9, 10]
            .iter()
            .position(|c| *c == category)
        {
            if !emoji.is_empty() {
                let group = &mut groups[index];
                if !group.is_empty() {
                    group.push(b' ' as u16);
                }
                group.extend(String::from_utf8_lossy(emoji).encode_utf16());
            }
        }
    }
    if !r.0.is_empty() {
        return None;
    }
    Some(Emoji { groups })
}
fn inflate(bytes: &[u8]) -> Option<Emoji> {
    if bytes.len() > COMPRESSED_MAX {
        return None;
    }
    let size = u32::from_be_bytes(bytes.get(..4)?.try_into().ok()?) as usize;
    if size == 0 || size > INFLATED_MAX {
        return None;
    }
    let mut output = vec![0; size];
    let mut actual = size as c_ulong;
    let compressed = &bytes[4..];
    if unsafe {
        uncompress(
            output.as_mut_ptr(),
            &mut actual,
            compressed.as_ptr(),
            compressed.len() as c_ulong,
        )
    } != 0
        || actual != size as c_ulong
    {
        return None;
    }
    decode(&output)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_emoji_load(path: Text) -> *mut Emoji {
    let parsed = (|| {
        let path = String::from_utf16(&path.copy()).ok()?;
        let mut bytes = Vec::new();
        std::fs::File::open(path)
            .ok()?
            .take(COMPRESSED_MAX as u64 + 1)
            .read_to_end(&mut bytes)
            .ok()?;
        inflate(&bytes)
    })();
    Box::into_raw(Box::new(parsed.unwrap_or_default()))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_emoji_free(p: *mut Emoji) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_emoji_count(p: &Emoji) -> usize {
    p.groups.len()
}
#[no_mangle]
pub extern "C" fn fllm_emoji_group(p: &Emoji, index: usize) -> Text {
    Text::view(p.groups.get(index).map(Vec::as_slice).unwrap_or_default())
}
#[cfg(test)]
mod tests {
    use super::*;
    fn frame() -> Vec<u8> {
        let mut b = 1u32.to_le_bytes().to_vec();
        for value in ["🙂", "smile"] {
            b.extend((value.len() as u32).to_le_bytes());
            b.extend(value.as_bytes());
        }
        b.extend(1u32.to_le_bytes());
        b.extend(1u32.to_le_bytes());
        b.extend(3u32.to_le_bytes());
        b.extend(b"joy");
        b
    }
    #[test]
    fn preserves_system_group_order_and_unicode() {
        let parsed = decode(&frame()).unwrap();
        assert_eq!(parsed.groups.len(), 9);
        assert_eq!(String::from_utf16(&parsed.groups[0]).unwrap(), "🙂");
        assert!(parsed.groups[1..].iter().all(Vec::is_empty));
    }
    #[test]
    fn rejects_partial_nested_lengths_and_trailing_bytes() {
        let b = frame();
        for n in 0..b.len() {
            assert!(decode(&b[..n]).is_none());
        }
        let mut b = frame();
        b.push(0);
        assert!(decode(&b).is_none());
        let mut b = frame();
        b[4..8].copy_from_slice(&(u32::MAX - 1).to_le_bytes());
        assert!(decode(&b).is_none());
        let mut b = frame();
        let offset = b.len() - 11;
        b[offset..offset + 4].copy_from_slice(&u32::MAX.to_le_bytes());
        assert!(decode(&b).is_none());
        assert!(decode(&10001u32.to_le_bytes()).is_none());
    }
    #[test]
    fn inflated_size_is_a_hard_cap_not_a_hint() {
        unsafe {
            unsafe extern "C" {
                fn compress(
                    dest: *mut u8,
                    len: *mut c_ulong,
                    src: *const u8,
                    src_len: c_ulong,
                ) -> i32;
            }
            let b = frame();
            let mut compressed = vec![0; 1024];
            let mut len = compressed.len() as c_ulong;
            assert_eq!(
                compress(
                    compressed.as_mut_ptr(),
                    &mut len,
                    b.as_ptr(),
                    b.len() as c_ulong
                ),
                0
            );
            compressed.truncate(len as usize);
            let mut wire = (b.len() as u32).to_be_bytes().to_vec();
            wire.extend(compressed);
            assert!(inflate(&wire).is_some());
            wire[..4].copy_from_slice(&4u32.to_be_bytes());
            assert!(inflate(&wire).is_none());
            wire[..4].copy_from_slice(&(b.len() as u32 + 1).to_be_bytes());
            assert!(inflate(&wire).is_none());
            wire[..4].copy_from_slice(&((INFLATED_MAX + 1) as u32).to_be_bytes());
            assert!(inflate(&wire).is_none());
        }
    }
}
