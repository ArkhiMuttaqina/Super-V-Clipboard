//! IPC Protocol messages between super-v-daemon and super-v-ui overlay.

use serde::{Deserialize, Serialize};
use crate::ClipboardItem;

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(tag = "type", content = "payload")]
pub enum IpcRequest {
    /// Request one page of clipboard history (`offset` rows skipped)
    GetHistory {
        limit: usize,
        #[serde(default)]
        offset: usize,
    },
    /// Select item and trigger synthetic paste
    PasteItem { id: i64 },
    /// Toggle pin state for an item
    TogglePin { id: i64 },
    /// Delete item from history
    DeleteItem { id: i64 },
    /// Clear all unpinned items
    ClearUnpinned,
    /// Delete every unpinned item; pinned rows survive
    ClearAll,
    /// Refresh a row's timestamp so it sorts first
    MoveToTop { id: i64 },
    /// Drop items older than `seconds` (History Vanish); pinned rows stay
    PurgeOlderThan { seconds: u64 },
    /// Search items via SQLite FTS5
    Search { query: String, limit: usize },
    /// Enforce storage retention limits
    EnforceRetention { max_count: usize, max_bytes: usize },
    /// Store text captured by the UI process (which owns the Wayland clipboard)
    Ingest { mime: String, text: String },
    /// Store an image the UI or the bridge captured to a temporary file
    IngestFile { mime: String, path: String },
    /// Inject Ctrl+V into the focused application without a history row
    InjectPaste,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(tag = "type", content = "payload")]
pub enum IpcResponse {
    History(Vec<ClipboardItem>),
    SearchResult(Vec<ClipboardItem>),
    RetentionResult { evicted_count: usize },
    PurgeResult { deleted: usize },
    Ack,
    Error(String),
}
