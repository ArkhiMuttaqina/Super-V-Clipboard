//! UNIX Domain Socket IPC Server for super-v-clipboard.

use anyhow::Result;
use std::path::{Path, PathBuf};
use std::sync::Arc;
use tokio::io::{AsyncBufReadExt, AsyncReadExt, AsyncWriteExt, BufReader};
use tokio::net::{UnixListener, UnixStream};
use tokio::sync::Mutex;

use super_v_core::ipc::{IpcRequest, IpcResponse};
use super_v_core::Database;
use crate::keyboard_injector::KeyboardInjector;

/// Cheap label for the log line: the JSON variant tag plus its id when present.
fn request_kind(parsed: &Result<IpcRequest, serde_json::Error>) -> String {
    match parsed {
        Ok(IpcRequest::GetHistory { limit, offset }) => format!("GetHistory({}+{})", limit, offset),
        Ok(IpcRequest::PasteItem { id }) => format!("PasteItem({})", id),
        Ok(IpcRequest::TogglePin { id }) => format!("TogglePin({})", id),
        Ok(IpcRequest::DeleteItem { id }) => format!("DeleteItem({})", id),
        Ok(IpcRequest::ClearAll) => "ClearAll".to_string(),
        Ok(IpcRequest::MoveToTop { id }) => format!("MoveToTop({})", id),
        Ok(IpcRequest::PurgeOlderThan { seconds }) => format!("PurgeOlderThan({}s)", seconds),
        Ok(IpcRequest::ClearUnpinned) => "ClearUnpinned".to_string(),
        Ok(IpcRequest::Search { query, limit }) => format!("Search({:?}, {})", query, limit),
        Ok(IpcRequest::EnforceRetention { max_count, max_bytes }) =>
            format!("EnforceRetention({}, {})", max_count, max_bytes),
        Ok(IpcRequest::Ingest { mime, text }) => format!("Ingest({}, {}B)", mime, text.len()),
        Ok(IpcRequest::IngestFile { mime, path }) => format!("IngestFile({}, {})", mime, path),
        Ok(IpcRequest::InjectPaste) => "InjectPaste".to_string(),
        Err(_) => "Malformed".to_string(),
    }
}

pub struct IpcServer {
    socket_path: PathBuf,
    db: Arc<Mutex<Database>>,
    injector: Arc<KeyboardInjector>,
}

impl IpcServer {
    pub fn new<P: AsRef<Path>>(socket_path: P, db: Arc<Mutex<Database>>) -> Self {
        Self {
            socket_path: socket_path.as_ref().to_path_buf(),
            db,
            injector: Arc::new(KeyboardInjector::new()),
        }
    }

    pub async fn run(&self) -> Result<()> {
        if self.socket_path.exists() {
            let _ = std::fs::remove_file(&self.socket_path);
        }

        let listener = UnixListener::bind(&self.socket_path)?;
        log::info!("IPC Server listening on {:?}", self.socket_path);

        loop {
            match listener.accept().await {
                Ok((stream, _addr)) => {
                    let db = Arc::clone(&self.db);
                    let injector = Arc::clone(&self.injector);
                    tokio::spawn(async move {
                        if let Err(e) = Self::handle_client(stream, db, injector).await {
                            log::warn!("IPC client error: {:?}", e);
                        }
                    });
                }
                Err(e) => {
                    log::error!("IPC accept error: {:?}", e);
                    break;
                }
            }
        }
        Ok(())
    }

    async fn handle_client(
        stream: UnixStream,
        db: Arc<Mutex<Database>>,
        injector: Arc<KeyboardInjector>,
    ) -> Result<()> {
        let (reader, mut writer) = stream.into_split();
        let mut reader = BufReader::new(reader);
        let mut line = String::new();

        loop {
            /* `lines()` buffers a line of any length; cap it so one runaway
             * client cannot grow the daemon without bound. */
            const MAX_LINE: u64 = 64 * 1024 * 1024;
            line.clear();
            let n = (&mut reader).take(MAX_LINE).read_line(&mut line).await?;
            if n == 0 {
                break;
            }
            if n as u64 >= MAX_LINE && !line.ends_with('\n') {
                return Err(anyhow::anyhow!("request line exceeds {} bytes", MAX_LINE));
            }
            if line.trim().is_empty() {
                continue;
            }

            let request_started = std::time::Instant::now();
            let parsed = serde_json::from_str::<IpcRequest>(&line);
            let request_label = request_kind(&parsed);
            let response = match parsed {
                Ok(IpcRequest::GetHistory { limit, offset }) => {
                    let db = db.lock().await;
                    match db.list_recent_page(limit, offset) {
                        Ok(items) => IpcResponse::History(items),
                        Err(e) => IpcResponse::Error(e.to_string()),
                    }
                }
                Ok(IpcRequest::Search { query, limit }) => {
                    let db = db.lock().await;
                    match db.search(&query, limit) {
                        Ok(items) => IpcResponse::SearchResult(items),
                        Err(e) => IpcResponse::Error(e.to_string()),
                    }
                }
                Ok(IpcRequest::TogglePin { id }) => {
                    let mut db = db.lock().await;
                    match db.toggle_pin(id) {
                        Ok(_) => IpcResponse::Ack,
                        Err(e) => IpcResponse::Error(e.to_string()),
                    }
                }
                Ok(IpcRequest::DeleteItem { id }) => {
                    let mut db = db.lock().await;
                    match db.delete_entry(id) {
                        Ok(_) => IpcResponse::Ack,
                        Err(e) => IpcResponse::Error(e.to_string()),
                    }
                }
                Ok(IpcRequest::ClearUnpinned) => {
                    let mut db = db.lock().await;
                    match db.clear_unpinned() {
                        Ok(_) => IpcResponse::Ack,
                        Err(e) => IpcResponse::Error(e.to_string()),
                    }
                }
                Ok(IpcRequest::MoveToTop { id }) => {
                    let mut db = db.lock().await;
                    match db.move_to_top(id) {
                        Ok(_) => IpcResponse::Ack,
                        Err(e) => IpcResponse::Error(e.to_string()),
                    }
                }
                Ok(IpcRequest::ClearAll) => {
                    let mut db = db.lock().await;
                    match db.clear_all() {
                        Ok(deleted) => {
                            log::info!("clear_all: removed {} rows", deleted);
                            IpcResponse::PurgeResult { deleted }
                        }
                        Err(e) => IpcResponse::Error(e.to_string()),
                    }
                }
                Ok(IpcRequest::PurgeOlderThan { seconds }) => {
                    let mut db = db.lock().await;
                    let now = std::time::SystemTime::now()
                        .duration_since(std::time::UNIX_EPOCH)
                        .map(|d| d.as_secs() as i64)
                        .unwrap_or(0);
                    match db.purge_older_than(now - seconds as i64) {
                        Ok(deleted) => {
                            if deleted > 0 {
                                log::info!("history vanish: removed {} rows older than {}s", deleted, seconds);
                            }
                            IpcResponse::PurgeResult { deleted }
                        }
                        Err(e) => IpcResponse::Error(e.to_string()),
                    }
                }
                Ok(IpcRequest::EnforceRetention { max_count, max_bytes }) => {
                    let mut db = db.lock().await;
                    match db.enforce_retention_limits(max_count, max_bytes) {
                        Ok(evicted_count) => IpcResponse::RetentionResult { evicted_count },
                        Err(e) => IpcResponse::Error(e.to_string()),
                    }
                }
                Ok(IpcRequest::IngestFile { mime, path }) => {
                    let data = std::fs::read(&path);
                    /* Only the UI's own clipboard spool files are disposable.
                     * Deleting the caller's file erased cache GIFs the moment
                     * one was picked, so a second pick found nothing. */
                    let disposable = std::path::Path::new(&path)
                        .file_name()
                        .and_then(|name| name.to_str())
                        .map(|name| name.starts_with("super-v-ui-clip-"))
                        .unwrap_or(false);
                    if disposable {
                        let _ = std::fs::remove_file(&path);
                    }
                    match data {
                        Ok(bytes) => {
                            let store = super_v_core::BlobStore::new(
                                super_v_core::default_blob_dir());
                            match store {
                                Ok(store) => {
                                    let mut db = db.lock().await;
                                    match db.insert_image(&store, &mime, &bytes) {
                                        Ok(item) => IpcResponse::History(vec![item]),
                                        Err(e) => IpcResponse::Error(e.to_string()),
                                    }
                                }
                                Err(e) => IpcResponse::Error(e.to_string()),
                            }
                        }
                        Err(e) => IpcResponse::Error(e.to_string()),
                    }
                }
                Ok(IpcRequest::Ingest { mime, text }) => {
                    let mut db = db.lock().await;
                    match db.insert_or_touch(&mime, text.as_bytes(), Some(text.as_str())) {
                        Ok(_) => IpcResponse::Ack,
                        Err(e) => IpcResponse::Error(e.to_string()),
                    }
                }
                Ok(IpcRequest::InjectPaste) => {
                    match injector.paste() {
                        Ok(_) => IpcResponse::Ack,
                        Err(e) => IpcResponse::Error(format!("Paste injection failed: {}", e)),
                    }
                }
                Ok(IpcRequest::PasteItem { id }) => {
                    match injector.paste() {
                        Ok(_) => {
                            log::info!("Paste triggered for item id={}", id);
                            IpcResponse::Ack
                        }
                        Err(e) => IpcResponse::Error(format!("Paste injection failed: {}", e)),
                    }
                }
                Err(e) => IpcResponse::Error(format!("Malformed request: {}", e)),
            };

            match &response {
                IpcResponse::Error(e) => log::warn!(
                    "{} failed after {:?}: {}",
                    request_label, request_started.elapsed(), e),
                /* The overlay polls GetHistory once a second while visible; at info
                 * level that is ~86k journal lines a day. */
                _ if request_label.starts_with("GetHistory") =>
                    log::debug!("{} ok in {:?}", request_label, request_started.elapsed()),
                _ => log::info!("{} ok in {:?}", request_label, request_started.elapsed()),
            }
            let mut out = serde_json::to_string(&response)?;
            out.push('\n');
            writer.write_all(out.as_bytes()).await?;
            writer.flush().await?;
        }

        Ok(())
    }
}
