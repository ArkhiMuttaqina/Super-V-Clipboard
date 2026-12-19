//! Core data models, SQLite storage, and deduplication engine for super-v-clipboard.

pub mod backend;
pub mod backup;
pub mod blob_store;
pub mod classifier;
pub mod gif_scanner;
pub mod glyphs;
pub mod ipc;
pub mod ipc_client;
pub mod positioning;
pub mod secret_filter;

use anyhow::Result;
use rusqlite::{params, Connection};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::path::Path;

pub use backup::BackupManager;
pub use blob_store::BlobStore;
pub use classifier::ContentCategory;
pub use gif_scanner::{GifItem, GifScanner};
pub use positioning::{Point, Rect, WindowPlacer};
pub use secret_filter::SecretFilter;

/// Blob directory shared by the daemon and the CLI helpers.
pub fn default_blob_dir() -> std::path::PathBuf {
    let base = std::env::var("XDG_DATA_HOME").ok()
        .filter(|v| !v.is_empty())
        .map(std::path::PathBuf::from)
        .unwrap_or_else(|| {
            let home = std::env::var("HOME").unwrap_or_else(|_| ".".into());
            std::path::PathBuf::from(home).join(".local").join("share")
        });
    base.join("super-v-clipboard").join("blobs")
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct ClipboardItem {
    pub id: Option<i64>,
    pub hash: String,
    pub mime: String,
    pub text: Option<String>,
    pub category: ContentCategory,
    pub blob_path: Option<String>,
    pub is_pinned: bool,
    pub is_sensitive: bool,
    pub byte_size: usize,
    pub created_at: i64,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum SortOrder {
    Recent,
    PinnedFirst,
    Alphabetical,
    SizeDesc,
}

pub struct Database {
    conn: Connection,
}

fn read_usize(row: &rusqlite::Row<'_>, index: usize) -> rusqlite::Result<usize> {
    let value: i64 = row.get(index)?;
    usize::try_from(value).map_err(|error| {
        rusqlite::Error::FromSqlConversionFailure(
            index,
            rusqlite::types::Type::Integer,
            Box::new(error),
        )
    })
}

impl Database {
    pub fn open<P: AsRef<Path>>(path: P) -> Result<Self> {
        let conn = Connection::open(path)?;
        // Durability is irrelevant for a clipboard; speed and lock robustness are.
        // WAL lets concurrent IPC readers in while the daemon holds a writer,
        // busy_timeout stops "database is locked" errors under bursty copies.
        // pragma_update() runs the statement through execute(), and setting
        // journal_mode returns a row, which execute() rejects. query_row is
        // the correct call for a pragma that answers.
        let _: String = conn.query_row("PRAGMA journal_mode=WAL", [], |r| r.get(0))?;
        conn.pragma_update(None, "synchronous", "OFF")?;
        conn.busy_timeout(std::time::Duration::from_secs(2))?;
        conn.execute_batch(
            "CREATE TABLE IF NOT EXISTS entries (
                 id INTEGER PRIMARY KEY AUTOINCREMENT,
                 hash TEXT UNIQUE NOT NULL,
                 mime TEXT NOT NULL,
                 text TEXT,
                 category TEXT NOT NULL DEFAULT 'text',
                 blob_path TEXT,
                 is_pinned BOOLEAN NOT NULL DEFAULT 0,
                 is_sensitive BOOLEAN NOT NULL DEFAULT 0,
                 byte_size INTEGER NOT NULL,
                 created_at INTEGER NOT NULL
             );
             CREATE INDEX IF NOT EXISTS idx_entries_created ON entries(created_at DESC);
             CREATE INDEX IF NOT EXISTS idx_entries_pinned ON entries(is_pinned);
             CREATE INDEX IF NOT EXISTS idx_entries_category ON entries(category);

             CREATE VIRTUAL TABLE IF NOT EXISTS entries_fts USING fts5(
                 text,
                 content='entries',
                 content_rowid='id'
             );

             CREATE TRIGGER IF NOT EXISTS entries_ai AFTER INSERT ON entries BEGIN
                 INSERT INTO entries_fts(rowid, text) VALUES (new.id, new.text);
             END;
             CREATE TRIGGER IF NOT EXISTS entries_ad AFTER DELETE ON entries BEGIN
                 INSERT INTO entries_fts(entries_fts, rowid, text) VALUES('delete', old.id, old.text);
             END;
             DROP TRIGGER IF EXISTS entries_au;
             CREATE TRIGGER IF NOT EXISTS entries_au AFTER UPDATE OF text ON entries BEGIN
                 INSERT INTO entries_fts(entries_fts, rowid, text) VALUES('delete', old.id, old.text);
                 INSERT INTO entries_fts(rowid, text) VALUES (new.id, new.text);
             END;",
        )?;

        let _ = conn.execute("ALTER TABLE entries ADD COLUMN category TEXT NOT NULL DEFAULT 'text'", []);
        let _ = conn.execute("ALTER TABLE entries ADD COLUMN is_sensitive BOOLEAN NOT NULL DEFAULT 0", []);

        Ok(Self { conn })
    }

    /// `last_insert_rowid()` is stale after an upsert that took the conflict
    /// branch, so ask for the row by its unique hash instead.
    fn id_for_hash(&self, hash: &str) -> Result<i64> {
        Ok(self.conn.query_row("SELECT id FROM entries WHERE hash = ?1", params![hash], |r| r.get(0))?)
    }

    pub fn insert_or_touch(&mut self, mime: &str, data: &[u8], text: Option<&str>) -> Result<ClipboardItem> {
        let mut hasher = Sha256::new();
        hasher.update(data);
        let hash = format!("{:x}", hasher.finalize());
        let now = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)?
            .as_secs() as i64;

        let category = ContentCategory::classify(mime, text);
        let is_sensitive = SecretFilter::is_sensitive(mime, text);
        let byte_size = i64::try_from(data.len())?;

        self.conn.execute(
            "INSERT INTO entries (hash, mime, text, category, is_sensitive, byte_size, created_at)
             VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7)
             ON CONFLICT(hash) DO UPDATE SET created_at = excluded.created_at, category = excluded.category, is_sensitive = excluded.is_sensitive",
            params![hash, mime, text, category.as_str(), is_sensitive, byte_size, now],
        )?;

        let id = self.id_for_hash(&hash)?;

        Ok(ClipboardItem {
            id: Some(id),
            hash,
            mime: mime.to_string(),
            text: text.map(|s| s.to_string()),
            category,
            blob_path: None,
            is_pinned: false,
            is_sensitive,
            byte_size: data.len(),
            created_at: now,
        })
    }


    /// Store an image payload in the blob store and record it in the history.
    pub fn insert_image(&mut self, store: &BlobStore, mime: &str, data: &[u8]) -> Result<ClipboardItem> {
        let ext = match mime {
            "image/jpeg" => "jpg",
            "image/webp" => "webp",
            "image/gif" => "gif",
            "image/bmp" => "bmp",
            _ => "png",
        };
        let (hash, path) = store.write_blob(data, ext)?;
        let now = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)?
            .as_secs() as i64;
        let category = ContentCategory::classify(mime, None);
        let byte_size = i64::try_from(data.len())?;

        self.conn.execute(
            "INSERT INTO entries (hash, mime, text, category, blob_path, is_sensitive, byte_size, created_at)
             VALUES (?1, ?2, NULL, ?3, ?4, 0, ?5, ?6)
             ON CONFLICT(hash) DO UPDATE SET created_at = excluded.created_at, blob_path = excluded.blob_path",
            params![hash, mime, category.as_str(), path.to_string_lossy().to_string(), byte_size, now],
        )?;

        let id = self.id_for_hash(&hash)?;
        Ok(ClipboardItem {
            id: Some(id),
            hash,
            mime: mime.to_string(),
            text: None,
            category,
            blob_path: Some(path.to_string_lossy().to_string()),
            is_pinned: false,
            is_sensitive: false,
            byte_size: data.len(),
            created_at: now,
        })
    }

    pub fn toggle_pin(&mut self, id: i64) -> Result<bool> {
        self.conn.execute(
            "UPDATE entries SET is_pinned = NOT is_pinned WHERE id = ?1",
            params![id],
        )?;
        let mut stmt = self.conn.prepare("SELECT is_pinned FROM entries WHERE id = ?1")?;
        let is_pinned: bool = stmt.query_row(params![id], |row| row.get(0))?;
        Ok(is_pinned)
    }

    pub fn delete_entry(&mut self, id: i64) -> Result<()> {
        let blob: Option<Option<String>> = self
            .conn
            .query_row("SELECT blob_path FROM entries WHERE id = ?1", params![id], |r| r.get(0))
            .ok();
        if let Some(Some(path)) = blob {
            let _ = std::fs::remove_file(path);
        }
        self.conn.execute("DELETE FROM entries WHERE id = ?1", params![id])?;
        Ok(())
    }

    pub fn clear_unpinned(&mut self) -> Result<usize> {
        let count = self.conn.execute("DELETE FROM entries WHERE is_pinned = 0", [])?;
        Ok(count)
    }

    /// Delete every *unpinned* row plus its blob. Pinned rows survive: "Delete
    /// All" in the UI means "clear my history", and an entry was pinned
    /// precisely to outlive that.
    pub fn clear_all(&mut self) -> Result<usize> {
        let blobs: Vec<Option<String>> = {
            let mut stmt = self.conn.prepare(
                "SELECT blob_path FROM entries WHERE is_pinned = 0",
            )?;
            let rows = stmt.query_map([], |r| r.get(0))?;
            rows.filter_map(|res| res.ok()).collect()
        };
        for path in blobs.into_iter().flatten() {
            let _ = std::fs::remove_file(path);
        }
        let count = self.conn.execute("DELETE FROM entries WHERE is_pinned = 0", [])?;
        Ok(count)
    }

    /// Bump a row to the front of the history by refreshing its timestamp.
    /// Ordering everywhere is `created_at DESC`, so this needs no extra column.
    pub fn move_to_top(&mut self, id: i64) -> Result<()> {
        let now = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)?
            .as_secs() as i64;
        self.conn
            .execute("UPDATE entries SET created_at = ?1 WHERE id = ?2", params![now, id])?;
        Ok(())
    }

    /// Drop rows created before `cutoff` (unix seconds) unless pinned,
    /// cleaning up their blobs. Implements the History Vanish timer.
    pub fn purge_older_than(&mut self, cutoff: i64) -> Result<usize> {
        let doomed: Vec<(i64, Option<String>)> = {
            let mut stmt = self.conn.prepare(
                "SELECT id, blob_path FROM entries WHERE is_pinned = 0 AND created_at < ?1",
            )?;
            let rows = stmt.query_map(params![cutoff], |r| Ok((r.get(0)?, r.get(1)?)))?;
            rows.filter_map(|res| res.ok()).collect()
        };
        let n = doomed.len();
        for (id, blob_path) in doomed {
            if let Some(path) = blob_path {
                let _ = std::fs::remove_file(path);
            }
            self.conn.execute("DELETE FROM entries WHERE id = ?1", params![id])?;
        }
        Ok(n)
    }

    pub fn enforce_retention_limits(&mut self, max_unpinned_count: usize, max_total_bytes: usize) -> Result<usize> {
        let current_count: usize = self.conn.query_row(
            "SELECT COUNT(*) FROM entries WHERE is_pinned = 0",
            [],
            |r| read_usize(r, 0),
        )?;

        let mut evicted = 0;
        if current_count > max_unpinned_count {
            let excess = current_count - max_unpinned_count;
            let excess = i64::try_from(excess)?;
            let ids_to_delete: Vec<(i64, Option<String>)> = {
                let mut stmt = self.conn.prepare(
                    "SELECT id, blob_path FROM entries WHERE is_pinned = 0 ORDER BY created_at ASC LIMIT ?1",
                )?;
                let rows = stmt.query_map([excess], |r| Ok((r.get(0)?, r.get(1)?)))?;
                rows.filter_map(|res| res.ok()).collect()
            };

            for (id, blob_path) in ids_to_delete {
                if let Some(path) = blob_path {
                    let _ = std::fs::remove_file(path);
                }
                self.conn.execute("DELETE FROM entries WHERE id = ?1", params![id])?;
                evicted += 1;
            }
        }

        let mut total_bytes: usize = self.conn.query_row(
            "SELECT COALESCE(SUM(byte_size), 0) FROM entries WHERE is_pinned = 0",
            [],
            |r| read_usize(r, 0),
        )?;

        while total_bytes > max_total_bytes {
            let oldest: Option<(i64, usize, Option<String>)> = {
                let mut stmt = self.conn.prepare(
                    "SELECT id, byte_size, blob_path FROM entries WHERE is_pinned = 0 ORDER BY created_at ASC LIMIT 1",
                )?;
                stmt.query_row([], |r| Ok((r.get(0)?, read_usize(r, 1)?, r.get(2)?))).ok()
            };

            match oldest {
                Some((id, size, blob_path)) => {
                    if let Some(path) = blob_path {
                        let _ = std::fs::remove_file(path);
                    }
                    self.conn.execute("DELETE FROM entries WHERE id = ?1", params![id])?;
                    total_bytes = total_bytes.saturating_sub(size);
                    evicted += 1;
                }
                None => break,
            }
        }

        Ok(evicted)
    }

    pub fn list_ordered(&self, limit: usize, sort: SortOrder) -> Result<Vec<ClipboardItem>> {
        self.list_page(limit, 0, sort)
    }

    /// One page of history. `id DESC` breaks `created_at` ties (one-second
    /// resolution) so consecutive pages never repeat or skip a row.
    pub fn list_page(&self, limit: usize, offset: usize, sort: SortOrder) -> Result<Vec<ClipboardItem>> {
        let query = match sort {
            SortOrder::Recent => {
                "SELECT id, hash, mime, text, category, blob_path, is_pinned, is_sensitive, byte_size, created_at
                 FROM entries
                 ORDER BY created_at DESC, id DESC
                 LIMIT ?1 OFFSET ?2"
            }
            SortOrder::PinnedFirst => {
                "SELECT id, hash, mime, text, category, blob_path, is_pinned, is_sensitive, byte_size, created_at
                 FROM entries
                 ORDER BY is_pinned DESC, created_at DESC, id DESC
                 LIMIT ?1 OFFSET ?2"
            }
            SortOrder::Alphabetical => {
                "SELECT id, hash, mime, text, category, blob_path, is_pinned, is_sensitive, byte_size, created_at
                 FROM entries
                 ORDER BY text ASC, id DESC
                 LIMIT ?1 OFFSET ?2"
            }
            SortOrder::SizeDesc => {
                "SELECT id, hash, mime, text, category, blob_path, is_pinned, is_sensitive, byte_size, created_at
                 FROM entries
                 ORDER BY byte_size DESC, id DESC
                 LIMIT ?1 OFFSET ?2"
            }
        };

        let mut stmt = self.conn.prepare(query)?;
        let rows = stmt.query_map([i64::try_from(limit)?, i64::try_from(offset)?], |row| {
            let cat_str: String = row.get(4)?;
            let category = match cat_str.as_str() {
                "url" => ContentCategory::Url,
                "color" => ContentCategory::ColorHex,
                "code" => ContentCategory::CodeSnippet,
                "email" => ContentCategory::Email,
                "image" => ContentCategory::Image,
                _ => ContentCategory::PlainText,
            };

            Ok(ClipboardItem {
                id: Some(row.get(0)?),
                hash: row.get(1)?,
                mime: row.get(2)?,
                text: row.get(3)?,
                category,
                blob_path: row.get(5)?,
                is_pinned: row.get(6)?,
                is_sensitive: row.get(7)?,
                byte_size: read_usize(row, 8)?,
                created_at: row.get(9)?,
            })
        })?;

        let mut items = Vec::new();
        for r in rows {
            items.push(r?);
        }
        Ok(items)
    }

    pub fn list_by_category(&self, limit: usize, category: ContentCategory) -> Result<Vec<ClipboardItem>> {
        let mut stmt = self.conn.prepare(
            "SELECT id, hash, mime, text, category, blob_path, is_pinned, is_sensitive, byte_size, created_at
             FROM entries
             WHERE category = ?1
             ORDER BY is_pinned DESC, created_at DESC
             LIMIT ?2",
        )?;
        let rows = stmt.query_map(params![category.as_str(), i64::try_from(limit)?], |row| {
            Ok(ClipboardItem {
                id: Some(row.get(0)?),
                hash: row.get(1)?,
                mime: row.get(2)?,
                text: row.get(3)?,
                category,
                blob_path: row.get(5)?,
                is_pinned: row.get(6)?,
                is_sensitive: row.get(7)?,
                byte_size: read_usize(row, 8)?,
                created_at: row.get(9)?,
            })
        })?;

        let mut items = Vec::new();
        for r in rows {
            items.push(r?);
        }
        Ok(items)
    }

    pub fn list_recent(&self, limit: usize) -> Result<Vec<ClipboardItem>> {
        self.list_page(limit, 0, SortOrder::PinnedFirst)
    }

    pub fn list_recent_page(&self, limit: usize, offset: usize) -> Result<Vec<ClipboardItem>> {
        self.list_page(limit, offset, SortOrder::PinnedFirst)
    }

    pub fn search(&self, query: &str, limit: usize) -> Result<Vec<ClipboardItem>> {
        let mut stmt = self.conn.prepare(
            "SELECT e.id, e.hash, e.mime, e.text, e.category, e.blob_path, e.is_pinned, e.is_sensitive, e.byte_size, e.created_at
             FROM entries e
             JOIN entries_fts fts ON e.id = fts.rowid
             WHERE entries_fts MATCH ?1
             ORDER BY e.is_pinned DESC, e.created_at DESC
             LIMIT ?2",
        )?;
        let rows = stmt.query_map(params![query, i64::try_from(limit)?], |row| {
            let cat_str: String = row.get(4)?;
            let category = match cat_str.as_str() {
                "url" => ContentCategory::Url,
                "color" => ContentCategory::ColorHex,
                "code" => ContentCategory::CodeSnippet,
                "email" => ContentCategory::Email,
                "image" => ContentCategory::Image,
                _ => ContentCategory::PlainText,
            };

            Ok(ClipboardItem {
                id: Some(row.get(0)?),
                hash: row.get(1)?,
                mime: row.get(2)?,
                text: row.get(3)?,
                category,
                blob_path: row.get(5)?,
                is_pinned: row.get(6)?,
                is_sensitive: row.get(7)?,
                byte_size: read_usize(row, 8)?,
                created_at: row.get(9)?,
            })
        })?;

        let mut items = Vec::new();
        for r in rows {
            items.push(r?);
        }
        Ok(items)
    }
}
