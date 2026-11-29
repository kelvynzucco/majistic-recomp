use std::collections::{HashMap, HashSet};
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::Mutex;
use std::time::UNIX_EPOCH;

use chrono::Local;

const XEX_RETAIL_KEY: [u8; 16] = [
    0x20, 0xB1, 0x85, 0xA5, 0x9D, 0x28, 0xFD, 0xC3,
    0x40, 0x58, 0x3F, 0xBB, 0x08, 0x96, 0xBF, 0x91,
];

const XDBF_SECTION_METADATA: u16 = 0x0001;
const XDBF_SECTION_IMAGE: u16 = 0x0002;
const XDBF_SECTION_STRING_TABLE: u16 = 0x0003;
const XDBF_ID_XSTC: u64 = 0x5853_5443;
const XDBF_ID_XACH: u64 = 0x5841_4348;

const FILETIME_EPOCH_DELTA: u64 = 116_444_736_000_000_000;

#[derive(Debug, Clone)]
pub struct CatalogAchievement {
    pub id: u32,
    pub label: String,
    pub description: String,
    pub unachieved_description: String,
    pub image_id: u32,
    pub gamerscore: u32,
}

#[derive(Debug, Clone)]
pub struct AchievementCatalog {
    pub items: Vec<CatalogAchievement>,
    pub icons: HashMap<u32, String>,
}

struct CachedCatalog {
    source_path: PathBuf,
    lang_id: u32,
    mtime_secs: u64,
    catalog: AchievementCatalog,
}

static CATALOG_CACHE: Mutex<Option<CachedCatalog>> = Mutex::new(None);

pub fn language_name_to_xlanguage(name: &str) -> u32 {
    match name.trim() {
        "Japanese" => 2,
        "German" => 3,
        "French" => 4,
        "Spanish" => 5,
        "Italian" => 6,
        "Korean" => 7,
        "Portuguese" => 9,
        "Russian" => 12,
        _ => 1, // English default
    }
}

pub fn load_achievement_catalog(game_data_dir: &Path, language_name: &str) -> Option<AchievementCatalog> {
    let lang_id = language_name_to_xlanguage(language_name);

    let xex_path = game_data_dir.join("default.xex");
    let unpacked_path = game_data_dir.join("unpacked").join("loaded-image.bin");

    let mut candidates: Vec<(PathBuf, bool)> = Vec::new();
    if xex_path.is_file() {
        candidates.push((xex_path, true));
    }
    if unpacked_path.is_file() {
        candidates.push((unpacked_path, false));
    }

    for (source_path, is_xex) in candidates {
        let mtime_secs = fs::metadata(&source_path)
            .and_then(|m| m.modified())
            .ok()
            .and_then(|t| t.duration_since(UNIX_EPOCH).ok())
            .map(|d| d.as_secs())
            .unwrap_or(0);

        if let Ok(guard) = CATALOG_CACHE.lock() {
            if let Some(ref cached) = *guard {
                if cached.source_path == source_path
                    && cached.lang_id == lang_id
                    && cached.mtime_secs == mtime_secs
                {
                    return Some(cached.catalog.clone());
                }
            }
        }

        let Ok(bytes) = fs::read(&source_path) else {
            continue;
        };

        let catalog = if is_xex {
            decrypt_xex2_payload(&bytes)
                .and_then(|dec| find_xdbf_offset(&dec).and_then(|off| parse_xdbf_catalog(&dec[off..], lang_id)))
        } else {
            find_xdbf_offset(&bytes).and_then(|off| parse_xdbf_catalog(&bytes[off..], lang_id))
        };

        if let Some(cat) = catalog {
            if let Ok(mut guard) = CATALOG_CACHE.lock() {
                *guard = Some(CachedCatalog {
                    source_path,
                    lang_id,
                    mtime_secs,
                    catalog: cat.clone(),
                });
            }
            return Some(cat);
        }
    }

    None
}

pub fn parse_unlocked_toml(content: &str) -> HashMap<u32, u64> {
    let mut unlocked = HashMap::new();
    let mut current_id: Option<u32> = None;
    let mut in_unlocked_array = false;

    for raw_line in content.lines() {
        let line = raw_line.split('#').next().unwrap_or("").trim();
        if line.is_empty() {
            continue;
        }

        if line.starts_with('[') && line.ends_with(']') {
            in_unlocked_array = false;
            current_id = None;
            let header = &line[1..line.len() - 1];
            if let Some(rest) = header.strip_prefix("unlocked.") {
                if let Ok(id) = rest.trim().parse::<u32>() {
                    if id != 0 {
                        current_id = Some(id);
                        unlocked.entry(id).or_insert(0);
                    }
                }
            }
            continue;
        }

        if let Some(id) = current_id {
            if let Some(val) = line.strip_prefix("filetime") {
                if let Some(rhs) = val.trim_start().strip_prefix('=') {
                    if let Ok(ft) = rhs.trim().parse::<u64>() {
                        unlocked.insert(id, ft);
                    }
                }
            }
            continue;
        }

        // Support legacy array syntax: unlocked = [1, 2, ...]
        if let Some(rest) = line.strip_prefix("unlocked") {
            let trimmed = rest.trim_start();
            if let Some(rhs) = trimmed.strip_prefix('=') {
                in_unlocked_array = true;
                collect_legacy_ids(rhs, &mut unlocked);
                if rhs.contains(']') {
                    in_unlocked_array = false;
                }
            }
        } else if in_unlocked_array {
            collect_legacy_ids(line, &mut unlocked);
            if line.contains(']') {
                in_unlocked_array = false;
            }
        }
    }

    unlocked
}

fn collect_legacy_ids(fragment: &str, out: &mut HashMap<u32, u64>) {
    for token in fragment.split(|c: char| !c.is_ascii_digit()) {
        if !token.is_empty() {
            if let Ok(id) = token.parse::<u32>() {
                if id != 0 {
                    out.entry(id).or_insert(0);
                }
            }
        }
    }
}

pub fn format_filetime(filetime: u64) -> Option<String> {
    if filetime <= FILETIME_EPOCH_DELTA {
        return None;
    }
    let unix_secs = ((filetime - FILETIME_EPOCH_DELTA) / 10_000_000) as i64;
    chrono::DateTime::from_timestamp(unix_secs, 0)
        .map(|dt| dt.with_timezone(&Local).format("%Y-%m-%d %H:%M").to_string())
}

fn read_u16_be(buf: &[u8], off: usize) -> Option<u16> {
    let slice = buf.get(off..off + 2)?;
    Some(u16::from_be_bytes([slice[0], slice[1]]))
}

fn read_u32_be(buf: &[u8], off: usize) -> Option<u32> {
    let slice = buf.get(off..off + 4)?;
    Some(u32::from_be_bytes([slice[0], slice[1], slice[2], slice[3]]))
}

fn read_u64_be(buf: &[u8], off: usize) -> Option<u64> {
    let slice = buf.get(off..off + 8)?;
    Some(u64::from_be_bytes([
        slice[0], slice[1], slice[2], slice[3], slice[4], slice[5], slice[6], slice[7],
    ]))
}

fn find_xdbf_offset(data: &[u8]) -> Option<usize> {
    const NEEDLE: &[u8; 8] = b"XDBF\x00\x00\x00\x01";
    const NEEDLE_ALT: &[u8; 8] = b"XDBF\x00\x01\x00\x00";

    let mut pos = 0usize;
    while pos + 24 <= data.len() {
        if let Some(rel) = data[pos..].windows(4).position(|w| w == b"XDBF") {
            let idx = pos + rel;
            if let Some(hdr) = data.get(idx..idx + 24) {
                let is_valid_ver = hdr.starts_with(NEEDLE) || hdr.starts_with(NEEDLE_ALT);
                if is_valid_ver {
                    let entry_count = read_u32_be(hdr, 8)? as usize;
                    let entry_used = read_u32_be(hdr, 12)? as usize;
                    let free_count = read_u32_be(hdr, 16)? as usize;
                    if entry_count > 0 && entry_used <= entry_count && entry_count < 4096 {
                        let content_off = 24usize
                            .checked_add(entry_count.checked_mul(18)?)?
                            .checked_add(free_count.checked_mul(8)?)?;
                        if idx + content_off <= data.len() {
                            return Some(idx);
                        }
                    }
                }
            }
            pos = idx + 4;
        } else {
            break;
        }
    }
    None
}

fn parse_xdbf_catalog(xdbf: &[u8], requested_lang: u32) -> Option<AchievementCatalog> {
    if xdbf.len() < 24 || &xdbf[0..4] != b"XDBF" {
        return None;
    }

    let entry_count = read_u32_be(xdbf, 8)? as usize;
    let entry_used = read_u32_be(xdbf, 12)? as usize;
    let free_count = read_u32_be(xdbf, 16)? as usize;

    if entry_used > entry_count {
        return None;
    }

    let content_off = 24usize
        .checked_add(entry_count.checked_mul(18)?)?
        .checked_add(free_count.checked_mul(8)?)?;
    if content_off > xdbf.len() {
        return None;
    }

    let get_entry = |section: u16, id: u64| -> Option<&[u8]> {
        for i in 0..entry_used {
            let o = 24 + i * 18;
            let e_sec = read_u16_be(xdbf, o)?;
            let e_id = read_u64_be(xdbf, o + 2)?;
            if e_sec == section && e_id == id {
                let off = read_u32_be(xdbf, o + 10)? as usize;
                let size = read_u32_be(xdbf, o + 14)? as usize;
                let start = content_off.checked_add(off)?;
                let end = start.checked_add(size)?;
                return xdbf.get(start..end);
            }
        }
        None
    };

    let xach = get_entry(XDBF_SECTION_METADATA, XDBF_ID_XACH)?;
    if xach.len() < 14 || &xach[0..4] != b"XACH" {
        return None;
    }
    let xach_count = read_u16_be(xach, 12)? as usize;

    let default_lang = get_entry(XDBF_SECTION_METADATA, XDBF_ID_XSTC)
        .and_then(|b| {
            if b.len() >= 16 && &b[0..4] == b"XSTC" {
                read_u32_be(b, 12)
            } else {
                None
            }
        })
        .unwrap_or(1);

    let mut strings = HashMap::new();
    for lang_candidate in [requested_lang, default_lang, 1] {
        if let Some(xstr) = get_entry(XDBF_SECTION_STRING_TABLE, lang_candidate as u64) {
            if xstr.len() >= 14 && &xstr[0..4] == b"XSTR" {
                if let Some(count) = read_u16_be(xstr, 12) {
                    let mut p = 14usize;
                    for _ in 0..count {
                        let Some(sid) = read_u16_be(xstr, p) else { break };
                        let Some(slen) = read_u16_be(xstr, p + 2) else { break };
                        p += 4;
                        let Some(raw) = xstr.get(p..p + slen as usize) else { break };
                        strings.insert(sid, String::from_utf8_lossy(raw).into_owned());
                        p += slen as usize;
                    }
                    if !strings.is_empty() {
                        break;
                    }
                }
            }
        }
    }

    let mut items = Vec::with_capacity(xach_count);
    let mut needed_images = HashSet::new();

    for i in 0..xach_count {
        let ap = 14 + i * 0x24;
        if ap + 0x24 > xach.len() {
            break;
        }
        let id = read_u16_be(xach, ap)? as u32;
        let label_id = read_u16_be(xach, ap + 2)?;
        let desc_id = read_u16_be(xach, ap + 4)?;
        let unach_id = read_u16_be(xach, ap + 6)?;
        let image_id = read_u32_be(xach, ap + 8)?;
        let gamerscore = read_u16_be(xach, ap + 12)? as u32;

        if id == 0 {
            continue;
        }
        needed_images.insert(image_id);

        let label = strings
            .get(&label_id)
            .cloned()
            .unwrap_or_else(|| format!("Achievement #{}", id));
        let description = strings.get(&desc_id).cloned().unwrap_or_default();
        let unachieved_description = strings
            .get(&unach_id)
            .cloned()
            .filter(|s| !s.is_empty())
            .unwrap_or_else(|| description.clone());

        items.push(CatalogAchievement {
            id,
            label,
            description,
            unachieved_description,
            image_id,
            gamerscore,
        });
    }

    let mut icons = HashMap::new();
    for img_id in needed_images {
        if let Some(img_bytes) = get_entry(XDBF_SECTION_IMAGE, img_id as u64) {
            if img_bytes.starts_with(b"\x89PNG\r\n\x1a\n") {
                icons.insert(
                    img_id,
                    format!("data:image/png;base64,{}", base64_encode(img_bytes)),
                );
            }
        }
    }

    Some(AchievementCatalog { items, icons })
}

fn decrypt_xex2_payload(bytes: &[u8]) -> Option<Vec<u8>> {
    if bytes.len() < 0x3000 || &bytes[0..4] != b"XEX2" {
        return None;
    }
    let pe_offset = read_u32_be(bytes, 8)? as usize;
    let sec_offset = read_u32_be(bytes, 0x10)? as usize;
    if pe_offset >= bytes.len() || sec_offset + 0x160 > bytes.len() {
        return None;
    }

    let enc_file_key: [u8; 16] = bytes[sec_offset + 0x150..sec_offset + 0x160].try_into().ok()?;
    let rk_retail = aes128_expand_key(&XEX_RETAIL_KEY);
    let file_key = aes128_decrypt_block(&rk_retail, &enc_file_key);
    let rk_file = aes128_expand_key(&file_key);

    let payload = &bytes[pe_offset..];
    let aligned_len = (payload.len() / 16) * 16;
    let mut out = vec![0u8; aligned_len];
    let mut prev = [0u8; 16];

    for (chunk_in, chunk_out) in payload[..aligned_len]
        .chunks_exact(16)
        .zip(out.chunks_exact_mut(16))
    {
        let blk: [u8; 16] = chunk_in.try_into().ok()?;
        let plain = aes128_decrypt_block(&rk_file, &blk);
        for i in 0..16 {
            chunk_out[i] = plain[i] ^ prev[i];
        }
        prev = blk;
    }

    Some(out)
}

// ==========================================
// Minimal Pure-Rust AES-128 & Base64
// ==========================================

const SBOX: [u8; 256] = [
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16,
];

const INV_SBOX: [u8; 256] = [
    0x52,0x09,0x6a,0xd5,0x30,0x36,0xa5,0x38,0xbf,0x40,0xa3,0x9e,0x81,0xf3,0xd7,0xfb,
    0x7c,0xe3,0x39,0x82,0x9b,0x2f,0xff,0x87,0x34,0x8e,0x43,0x44,0xc4,0xde,0xe9,0xcb,
    0x54,0x7b,0x94,0x32,0xa6,0xc2,0x23,0x3d,0xee,0x4c,0x95,0x0b,0x42,0xfa,0xc3,0x4e,
    0x08,0x2e,0xa1,0x66,0x28,0xd9,0x24,0xb2,0x76,0x5b,0xa2,0x49,0x6d,0x8b,0xd1,0x25,
    0x72,0xf8,0xf6,0x64,0x86,0x68,0x98,0x16,0xd4,0xa4,0x5c,0xcc,0x5d,0x65,0xb6,0x92,
    0x6c,0x70,0x48,0x50,0xfd,0xed,0xb9,0xda,0x5e,0x15,0x46,0x57,0xa7,0x8d,0x9d,0x84,
    0x90,0xd8,0xab,0x00,0x8c,0xbc,0xd3,0x0a,0xf7,0xe4,0x58,0x05,0xb8,0xb3,0x45,0x06,
    0xd0,0x2c,0x1e,0x8f,0xca,0x3f,0x0f,0x02,0xc1,0xaf,0xbd,0x03,0x01,0x13,0x8a,0x6b,
    0x3a,0x91,0x11,0x41,0x4f,0x67,0xdc,0xea,0x97,0xf2,0xcf,0xce,0xf0,0xb4,0xe6,0x73,
    0x96,0xac,0x74,0x22,0xe7,0xad,0x35,0x85,0xe2,0xf9,0x37,0xe8,0x1c,0x75,0xdf,0x6e,
    0x47,0xf1,0x1a,0x71,0x1d,0x29,0xc5,0x89,0x6f,0xb7,0x62,0x0e,0xaa,0x18,0xbe,0x1b,
    0xfc,0x56,0x3e,0x4b,0xc6,0xd2,0x79,0x20,0x9a,0xdb,0xc0,0xfe,0x78,0xcd,0x5a,0xf4,
    0x1f,0xdd,0xa8,0x33,0x88,0x07,0xc7,0x31,0xb1,0x12,0x10,0x59,0x27,0x80,0xec,0x5f,
    0x60,0x51,0x7f,0xa9,0x19,0xb5,0x4a,0x0d,0x2d,0xe5,0x7a,0x9f,0x93,0xc9,0x9c,0xef,
    0xa0,0xe0,0x3b,0x4d,0xae,0x2a,0xf5,0xb0,0xc8,0xeb,0xbb,0x3c,0x83,0x53,0x99,0x61,
    0x17,0x2b,0x04,0x7e,0xba,0x77,0xd6,0x26,0xe1,0x69,0x14,0x63,0x55,0x21,0x0c,0x7d,
];

const RCON: [u8; 10] = [0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1b, 0x36];

fn aes128_expand_key(key: &[u8; 16]) -> [u8; 176] {
    let mut rk = [0u8; 176];
    rk[..16].copy_from_slice(key);
    for i in 4..44 {
        let mut t0 = rk[(i - 1) * 4];
        let mut t1 = rk[(i - 1) * 4 + 1];
        let mut t2 = rk[(i - 1) * 4 + 2];
        let mut t3 = rk[(i - 1) * 4 + 3];
        if i % 4 == 0 {
            let old_t0 = t0;
            t0 = SBOX[t1 as usize] ^ RCON[i / 4 - 1];
            t1 = SBOX[t2 as usize];
            t2 = SBOX[t3 as usize];
            t3 = SBOX[old_t0 as usize];
        }
        rk[i * 4] = rk[(i - 4) * 4] ^ t0;
        rk[i * 4 + 1] = rk[(i - 4) * 4 + 1] ^ t1;
        rk[i * 4 + 2] = rk[(i - 4) * 4 + 2] ^ t2;
        rk[i * 4 + 3] = rk[(i - 4) * 4 + 3] ^ t3;
    }
    rk
}

#[inline(always)]
fn xtime(a: u8) -> u8 {
    (a << 1) ^ (((a >> 7) & 1) * 0x1b)
}

fn aes128_decrypt_block(rk: &[u8; 176], input: &[u8; 16]) -> [u8; 16] {
    let mut s = *input;

    let add_rk = |s: &mut [u8; 16], round: usize| {
        let base = round * 16;
        for i in 0..16 {
            s[i] ^= rk[base + i];
        }
    };

    let inv_shift_rows = |s: &mut [u8; 16]| {
        let t = s[13];
        s[13] = s[9];
        s[9] = s[5];
        s[5] = s[1];
        s[1] = t;

        s.swap(2, 10);
        s.swap(6, 14);

        let t = s[3];
        s[3] = s[7];
        s[7] = s[11];
        s[11] = s[15];
        s[15] = t;
    };

    let inv_sub_bytes = |s: &mut [u8; 16]| {
        for b in s.iter_mut() {
            *b = INV_SBOX[*b as usize];
        }
    };

    let inv_mix_columns = |s: &mut [u8; 16]| {
        for c in 0..4 {
            let o = c * 4;
            let a0 = s[o];
            let a1 = s[o + 1];
            let a2 = s[o + 2];
            let a3 = s[o + 3];

            let b0_2 = xtime(a0);
            let b0_4 = xtime(b0_2);
            let b0_8 = xtime(b0_4);

            let b1_2 = xtime(a1);
            let b1_4 = xtime(b1_2);
            let b1_8 = xtime(b1_4);

            let b2_2 = xtime(a2);
            let b2_4 = xtime(b2_2);
            let b2_8 = xtime(b2_4);

            let b3_2 = xtime(a3);
            let b3_4 = xtime(b3_2);
            let b3_8 = xtime(b3_4);

            // 14 = 8+4+2, 11 = 8+2+1, 13 = 8+4+1, 9 = 8+1
            s[o] = (b0_8 ^ b0_4 ^ b0_2) ^ (b1_8 ^ b1_2 ^ a1) ^ (b2_8 ^ b2_4 ^ a2) ^ (b3_8 ^ a3);
            s[o + 1] = (b0_8 ^ a0) ^ (b1_8 ^ b1_4 ^ b1_2) ^ (b2_8 ^ b2_2 ^ a2) ^ (b3_8 ^ b3_4 ^ a3);
            s[o + 2] = (b0_8 ^ b0_4 ^ a0) ^ (b1_8 ^ a1) ^ (b2_8 ^ b2_4 ^ b2_2) ^ (b3_8 ^ b3_2 ^ a3);
            s[o + 3] = (b0_8 ^ b0_2 ^ a0) ^ (b1_8 ^ b1_4 ^ a1) ^ (b2_8 ^ a2) ^ (b3_8 ^ b3_4 ^ b3_2);
        }
    };

    add_rk(&mut s, 10);
    for r in (1..=9).rev() {
        inv_shift_rows(&mut s);
        inv_sub_bytes(&mut s);
        add_rk(&mut s, r);
        inv_mix_columns(&mut s);
    }
    inv_shift_rows(&mut s);
    inv_sub_bytes(&mut s);
    add_rk(&mut s, 0);
    s
}

fn base64_encode(data: &[u8]) -> String {
    const TABLE: &[u8; 64] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut out = String::with_capacity(((data.len() + 2) / 3) * 4);
    for chunk in data.chunks(3) {
        let b0 = chunk[0] as u32;
        let b1 = if chunk.len() > 1 { chunk[1] as u32 } else { 0 };
        let b2 = if chunk.len() > 2 { chunk[2] as u32 } else { 0 };
        let n = (b0 << 16) | (b1 << 8) | b2;
        out.push(TABLE[((n >> 18) & 0x3F) as usize] as char);
        out.push(TABLE[((n >> 12) & 0x3F) as usize] as char);
        out.push(if chunk.len() > 1 {
            TABLE[((n >> 6) & 0x3F) as usize] as char
        } else {
            '='
        });
        out.push(if chunk.len() > 2 {
            TABLE[(n & 0x3F) as usize] as char
        } else {
            '='
        });
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_load_catalog_from_local_game_data() {
        let game_data = Path::new("..").join("..").join("game-data");
        if game_data.join("default.xex").is_file() {
            let cat = load_achievement_catalog(&game_data, "English").expect("catalog should load");
            assert_eq!(cat.items.len(), 41);
            assert!(!cat.icons.is_empty());
        }
    }
}
