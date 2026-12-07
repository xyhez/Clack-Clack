use crate::contract::UpdateInfo;
use crate::state::AppState;
use base64::{engine::general_purpose::STANDARD, Engine as _};
use ed25519_dalek::{Signature, Verifier, VerifyingKey};
use reqwest::blocking::Client;
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::collections::HashMap;
use std::fs::{self, File};
use std::io::{Read, Write};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::time::Duration;
use tauri::{AppHandle, Emitter, Manager};

// 注意：方案文档记录的字符串以 `R` 开头，但用它解码是 33 字节且验签失败；
// 二进制中紧邻更新地址的实际 Ed25519 公钥是下面这 32 字节（去掉前导 `R`）。
pub const PUBLIC_KEY_B64: &str = "khDm1TiyNrxVZXTKAB2t4OpQctDpG0W/xs9xMAMDRog=";

const MANIFEST_SOURCES: [&str; 2] = [
    "https://raw.githubusercontent.com/Chingyim/Clack-Clack/main/latest.json",
    "https://gitee.com/chingyim/clack-clack/raw/master/latest.json",
];

const GITHUB_RELEASE_BASE: &str = "https://github.com/Chingyim/Clack-Clack/releases/download";

#[derive(Clone, Debug, Deserialize)]
struct Manifest {
    version: String,
    notes: Option<String>,
    assets: HashMap<String, Asset>,
}

#[derive(Clone, Debug, Deserialize)]
struct Asset {
    file: String,
    sha256: String,
    size: u64,
}

#[derive(Clone, Debug, Serialize)]
struct Progress {
    downloaded: u64,
    total: u64,
}

pub fn check(app: &AppHandle) -> Result<UpdateInfo, String> {
    let manifest = fetch_manifest()?;
    let current = app.package_info().version.to_string();
    let current_version = semver::Version::parse(&current).map_err(|e| e.to_string())?;
    let latest_version =
        semver::Version::parse(&manifest.version).map_err(|e| e.to_string())?;

    let asset = if latest_version > current_version {
        linux_asset(&manifest)
    } else {
        None
    };

    let (available, size, file) = match asset {
        Some(asset) => (true, Some(asset.size), Some(asset.file)),
        None => (false, None, None),
    };

    log::info!(
        "更新检查: current={current} latest={} available={available}",
        manifest.version
    );
    Ok(UpdateInfo {
        current,
        available,
        version: Some(manifest.version),
        notes: manifest.notes,
        size,
        file,
    })
}

pub fn download(app: &AppHandle, requested_file: &str) -> Result<String, String> {
    let manifest = fetch_manifest()?;
    let asset = manifest
        .assets
        .values()
        .find(|asset| asset.file == requested_file)
        .cloned()
        .ok_or_else(|| "更新清单中不存在该文件".to_string())?;

    let safe_name = Path::new(&asset.file)
        .file_name()
        .and_then(|name| name.to_str())
        .ok_or_else(|| "更新文件名非法".to_string())?
        .to_string();

    let url = if asset.file.starts_with("https://") || asset.file.starts_with("http://") {
        asset.file.clone()
    } else {
        format!(
            "{}/v{}/{}",
            GITHUB_RELEASE_BASE, manifest.version, asset.file
        )
    };

    let directory = dirs::cache_dir()
        .unwrap_or_else(|| PathBuf::from("."))
        .join("clack-clack")
        .join("updates");
    fs::create_dir_all(&directory).map_err(|e| e.to_string())?;
    let target = directory.join(&safe_name);

    let state = app.state::<AppState>();
    state.update_cancel.store(false, Ordering::SeqCst);
    let app = app.clone();
    let total_hint = asset.size;
    download_asset(
        &url,
        &target,
        &asset.sha256,
        asset.size,
        &state.update_cancel,
        |downloaded, total| {
            let total = if total > 0 { total } else { total_hint };
            if let Err(error) = app.emit(
                "update-progress",
                Progress {
                    downloaded,
                    total,
                },
            ) {
                log::debug!("update-progress 发送失败: {error}");
            }
        },
    )?;
    log::info!("更新包已下载: {}", target.display());
    Ok(target.to_string_lossy().into_owned())
}

pub fn cancel(app: &AppHandle) {
    app.state::<AppState>()
        .update_cancel
        .store(true, Ordering::SeqCst);
}

fn linux_asset(manifest: &Manifest) -> Option<Asset> {
    let arch = std::env::consts::ARCH;
    let mut keys: Vec<String> = Vec::new();
    match arch {
        "x86_64" => {
            keys.push("linux-x64".into());
            keys.push("linux-amd64".into());
            keys.push("linux-x86_64".into());
            keys.push("appimage-x64".into());
            keys.push("deb-x64".into());
        }
        "aarch64" => {
            keys.push("linux-arm64".into());
            keys.push("linux-aarch64".into());
        }
        _ => {}
    }
    keys.push(format!("linux-{arch}"));
    // 通用键放最后，避免在 arm64 上误选 x64 资产。
    keys.push("linux".into());
    keys.iter()
        .find_map(|key| manifest.assets.get(key).cloned())
}

fn fetch_manifest() -> Result<Manifest, String> {
    let client = Client::builder()
        .timeout(Duration::from_secs(8))
        .user_agent("Clack-Clack-Linux/0.2.41")
        .build()
        .map_err(|e| e.to_string())?;

    let mut last_error = String::new();
    let mut signature_error: Option<String> = None;

    for url in MANIFEST_SOURCES {
        match fetch_one(&client, url) {
            Ok(manifest) => return Ok(manifest),
            Err(FetchError::Signature(message)) => {
                signature_error = Some(message);
                last_error = "更新清单签名校验失败".into();
            }
            Err(FetchError::Other(message)) => {
                last_error = message;
            }
        }
    }

    if let Some(message) = signature_error {
        return Err(message);
    }
    Err(format!("更新清单获取失败: {last_error}"))
}

enum FetchError {
    Signature(String),
    Other(String),
}

fn fetch_one(client: &Client, manifest_url: &str) -> Result<Manifest, FetchError> {
    let manifest_bytes = client
        .get(manifest_url)
        .send()
        .and_then(|response| response.error_for_status())
        .and_then(|response| response.bytes())
        .map_err(|e| FetchError::Other(format!("{manifest_url}: {e}")))?;

    let signature_url = format!("{manifest_url}.sig");
    let signature_bytes = client
        .get(&signature_url)
        .send()
        .and_then(|response| response.error_for_status())
        .and_then(|response| response.bytes())
        .map_err(|e| FetchError::Other(format!("{signature_url}: {e}")))?;

    verify_signature(&manifest_bytes, &signature_bytes, PUBLIC_KEY_B64)
        .map_err(FetchError::Signature)?;

    serde_json::from_slice(&manifest_bytes)
        .map_err(|e| FetchError::Other(format!("更新清单解析失败: {e}")))
}

pub fn verify_signature(
    manifest: &[u8],
    signature_base64: &[u8],
    public_key_base64: &str,
) -> Result<(), String> {
    let key_bytes = STANDARD
        .decode(public_key_base64.trim())
        .map_err(|e| format!("公钥解码失败: {e}"))?;
    let key_bytes: [u8; 32] = key_bytes
        .try_into()
        .map_err(|_| "公钥长度不是 32 字节".to_string())?;
    let verifying_key =
        VerifyingKey::from_bytes(&key_bytes).map_err(|e| format!("公钥非法: {e}"))?;

    let signature_text =
        std::str::from_utf8(signature_base64).map_err(|_| "签名不是合法文本".to_string())?;
    let signature_bytes = STANDARD
        .decode(signature_text.trim())
        .map_err(|e| format!("签名解码失败: {e}"))?;
    let signature = Signature::from_slice(&signature_bytes)
        .map_err(|e| format!("签名长度非法: {e}"))?;

    verifying_key
        .verify(manifest, &signature)
        .map_err(|_| "更新清单签名校验失败".to_string())
}

fn download_asset<F>(
    url: &str,
    target: &Path,
    expected_sha256: &str,
    expected_size: u64,
    cancel: &AtomicBool,
    mut progress: F,
) -> Result<(), String>
where
    F: FnMut(u64, u64),
{
    if cancel.load(Ordering::SeqCst) {
        return Err("下载已取消".into());
    }

    let client = Client::builder()
        .timeout(Duration::from_secs(600))
        .user_agent("Clack-Clack-Linux/0.2.41")
        .build()
        .map_err(|e| e.to_string())?;
    let mut response = client
        .get(url)
        .send()
        .and_then(|response| response.error_for_status())
        .map_err(|e| format!("下载失败: {e}"))?;

    let total = response.content_length().unwrap_or(expected_size);
    progress(0, total);

    let part = target.with_extension("part");
    let mut file = File::create(&part).map_err(|e| e.to_string())?;
    let mut hasher = Sha256::new();
    let mut downloaded = 0u64;
    let mut buffer = [0u8; 64 * 1024];

    loop {
        if cancel.load(Ordering::SeqCst) {
            drop(file);
            let _ = fs::remove_file(&part);
            return Err("下载已取消".into());
        }
        let read = match response.read(&mut buffer) {
            Ok(read) => read,
            Err(error) => {
                drop(file);
                let _ = fs::remove_file(&part);
                return Err(format!("读取更新包失败: {error}"));
            }
        };
        if read == 0 {
            break;
        }
        if let Err(error) = file.write_all(&buffer[..read]) {
            drop(file);
            let _ = fs::remove_file(&part);
            return Err(format!("写入更新包失败: {error}"));
        }
        hasher.update(&buffer[..read]);
        downloaded += read as u64;
        progress(downloaded, total);
    }

    file.flush().map_err(|e| e.to_string())?;
    drop(file);

    let digest = hex::encode(hasher.finalize());
    if !digest.eq_ignore_ascii_case(expected_sha256) {
        let _ = fs::remove_file(&part);
        return Err("更新包 sha256 校验失败".into());
    }
    if expected_size > 0 && downloaded != expected_size {
        let _ = fs::remove_file(&part);
        return Err(format!(
            "更新包大小不符: 期望 {expected_size}, 实际 {downloaded}"
        ));
    }

    fs::rename(&part, target).map_err(|e| e.to_string())?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::net::TcpListener;
    use std::thread;

    const UPSTREAM_MANIFEST: &[u8] = include_bytes!("../tests/fixtures/latest.json");
    const UPSTREAM_SIGNATURE: &[u8] = include_bytes!("../tests/fixtures/latest.json.sig");

    #[test]
    fn upstream_signature_verifies() {
        verify_signature(UPSTREAM_MANIFEST, UPSTREAM_SIGNATURE, PUBLIC_KEY_B64)
            .expect("上游签名应通过");
        let manifest: Manifest = serde_json::from_slice(UPSTREAM_MANIFEST).expect("清单解析");
        assert_eq!(manifest.version, "0.2.41");
        assert!(manifest.assets.contains_key("macos-arm64"));
    }

    #[test]
    #[ignore = "需要网络，手动执行 cargo test live_upstream_manifest_verifies -- --ignored"]
    fn live_upstream_manifest_verifies() {
        let manifest = fetch_manifest().expect("线上清单应可获取并通过验签");
        assert!(semver::Version::parse(&manifest.version).is_ok());
        assert!(manifest.assets.contains_key("macos-arm64"));
        assert!(manifest.assets.contains_key("windows-x64"));
        assert!(manifest.assets.values().all(|asset| !asset.sha256.is_empty()));
    }

    #[test]
    fn tampered_manifest_is_rejected() {
        let mut tampered = UPSTREAM_MANIFEST.to_vec();
        tampered[0] ^= 1;
        assert!(verify_signature(&tampered, UPSTREAM_SIGNATURE, PUBLIC_KEY_B64).is_err());
    }

    #[test]
    fn generated_signature_roundtrip() {
        use ed25519_dalek::{Signer, SigningKey};
        let key = SigningKey::from_bytes(&[7u8; 32]);
        let message = b"clack-clack-update-test";
        let signature = key.sign(message);
        let signature_base64 = STANDARD.encode(signature.to_bytes());
        let public_base64 = STANDARD.encode(key.verifying_key().to_bytes());
        verify_signature(message, signature_base64.as_bytes(), &public_base64)
            .expect("自签名应通过");
    }

    #[test]
    fn offline_manifest_fetch_fails() {
        let client = Client::builder()
            .timeout(Duration::from_secs(2))
            .build()
            .expect("client");
        let result = fetch_one(&client, "http://127.0.0.1:1/latest.json");
        assert!(matches!(result, Err(FetchError::Other(_))));
    }

    #[test]
    fn download_reports_progress_and_verifies_hash() {
        let body = b"clack-clack-update-payload".repeat(2048);
        let digest = hex::encode(Sha256::digest(&body));
        let (url, server) = serve_once(body.clone());
        let directory = tempfile::tempdir().expect("tempdir");
        let target = directory.path().join("asset.bin");
        let cancel = AtomicBool::new(false);
        let mut samples = Vec::new();
        download_asset(
            &url,
            &target,
            &digest,
            body.len() as u64,
            &cancel,
            |downloaded, total| samples.push((downloaded, total)),
        )
        .expect("下载应成功");
        server.join().expect("server");
        assert_eq!(fs::read(&target).expect("read"), body);
        assert!(samples.len() > 1, "应产生多次进度回调");
        assert_eq!(samples.last().map(|sample| sample.0), Some(body.len() as u64));
    }

    #[test]
    fn download_cancel_stops_early() {
        let directory = tempfile::tempdir().expect("tempdir");
        let target = directory.path().join("asset.bin");
        let cancel = AtomicBool::new(true);
        let result = download_asset(
            "http://127.0.0.1:1/asset.bin",
            &target,
            "00",
            1,
            &cancel,
            |_, _| {},
        );
        assert!(result.is_err());
        assert!(!target.exists());
    }

    #[test]
    fn download_hash_mismatch_is_rejected() {
        let body = b"wrong-hash-payload".to_vec();
        let (url, server) = serve_once(body.clone());
        let directory = tempfile::tempdir().expect("tempdir");
        let target = directory.path().join("asset.bin");
        let cancel = AtomicBool::new(false);
        let result = download_asset(
            &url,
            &target,
            "deadbeef",
            body.len() as u64,
            &cancel,
            |_, _| {},
        );
        server.join().expect("server");
        assert!(result.is_err());
        assert!(!target.exists());
    }

    fn serve_once(body: Vec<u8>) -> (String, thread::JoinHandle<()>) {
        let listener = TcpListener::bind("127.0.0.1:0").expect("bind");
        let address = listener.local_addr().expect("addr");
        let handle = thread::spawn(move || {
            let (mut stream, _) = listener.accept().expect("accept");
            let mut request = [0u8; 4096];
            let _ = stream.read(&mut request);
            let header = format!(
                "HTTP/1.1 200 OK\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
                body.len()
            );
            stream.write_all(header.as_bytes()).expect("header");
            stream.write_all(&body).expect("body");
        });
        (format!("http://{address}/asset.bin"), handle)
    }
}
