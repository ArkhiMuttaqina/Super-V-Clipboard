use super_v_core::glyphs::GlyphIndex;
use super_v_core::{
    classifier::ContentCategory,
    positioning::{Point, Rect, WindowPlacer},
    secret_filter::SecretFilter,
    BackupManager, BlobStore, Database, SortOrder,
};

#[test]
fn test_classifier_all_variants() {
    assert_eq!(ContentCategory::classify("image/png", None), ContentCategory::Image);
    assert_eq!(ContentCategory::classify("text/plain", Some("#308b53")), ContentCategory::ColorHex);
    assert_eq!(ContentCategory::classify("text/plain", Some("https://example.com/api")), ContentCategory::Url);
    assert_eq!(ContentCategory::classify("text/plain", Some("user@domain.com")), ContentCategory::Email);
    assert_eq!(ContentCategory::classify("text/plain", Some("fn main() { println!(); }")), ContentCategory::CodeSnippet);
    assert_eq!(ContentCategory::classify("text/plain", Some("Ordinary text")), ContentCategory::PlainText);
}

#[test]
fn test_secret_filter_detection_and_masking() {
    assert!(SecretFilter::is_sensitive("application/x-secret", Some("plain")));
    assert!(SecretFilter::is_sensitive("text/plain", Some("-----BEGIN PRIVATE KEY-----\nMIIE...")));
    assert!(SecretFilter::is_sensitive("text/plain", Some("ghp_1234567890abcdefghijklmnopqrstuvwxyz")));
    assert!(SecretFilter::is_sensitive("text/plain", Some("xoxb-1234567890-abcdefghij")));
    assert!(SecretFilter::is_sensitive("text/plain", Some("8628677107:AAHH6NDDPkE3koiQQcmA50I_8DcC7WX6H4I")));
    assert!(!SecretFilter::is_sensitive("text/plain", Some("Just a normal shopping list")));

    let masked = SecretFilter::mask_preview("ghp_1234567890abcdefghijklmnopqrstuvwxyz");
    assert!(masked.contains("••••••••"));
    assert!(masked.starts_with("ghp"));
}

#[test]
fn test_database_crud_and_sorting() {
    let mut db = Database::open(":memory:").expect("Failed to open db");

    let item1 = db.insert_or_touch("text/plain", b"Alpha item", Some("Alpha item")).unwrap();
    let item2 = db.insert_or_touch("text/plain", b"Beta item", Some("Beta item")).unwrap();

    // Test pinning
    let is_pinned = db.toggle_pin(item1.id.unwrap()).unwrap();
    assert!(is_pinned);

    // Test list_ordered with PinnedFirst
    let items = db.list_ordered(10, SortOrder::PinnedFirst).unwrap();
    assert_eq!(items.len(), 2);
    assert_eq!(items[0].id, item1.id);
    assert_eq!(items[0].byte_size, b"Alpha item".len());

    // Test list_ordered with Alphabetical
    let items_alpha = db.list_ordered(10, SortOrder::Alphabetical).unwrap();
    assert_eq!(items_alpha[0].text.as_deref(), Some("Alpha item"));
    assert_eq!(items_alpha[1].text.as_deref(), Some("Beta item"));

    // Test search FTS5
    let search_res = db.search("Alpha*", 5).unwrap();
    assert_eq!(search_res.len(), 1);
    assert_eq!(search_res[0].id, item1.id);

    // Test delete
    db.delete_entry(item2.id.unwrap()).unwrap();
    assert_eq!(db.list_recent(10).unwrap().len(), 1);
}

#[test]
fn test_blob_store_and_eviction() {
    let dir = "/tmp/super-v-unit-test-blobs";
    let store = BlobStore::new(dir).unwrap();

    let (hash, path) = store.write_blob(b"sample media content", "gif").unwrap();
    assert!(path.exists());

    let read_back = store.read_blob(&hash, "gif").unwrap();
    assert_eq!(read_back, b"sample media content");

    let total = store.total_storage_bytes().unwrap();
    assert!(total > 0);

    let deleted = store.delete_blob(&path.to_string_lossy()).unwrap();
    assert!(deleted);
    let _ = std::fs::remove_dir_all(dir);
}

#[test]
fn test_backup_restore_round_trip() {
    let mut db = Database::open(":memory:").expect("Failed to open db");
    db.insert_or_touch("text/plain", b"Item 1", Some("Item 1")).unwrap();
    db.insert_or_touch("text/plain", b"Item 2", Some("Item 2")).unwrap();

    let path = "/tmp/super-v-unit-test-backup.json";
    let exported = BackupManager::export_to_json(&db, path).unwrap();
    assert_eq!(exported, 2);

    let mut db_new = Database::open(":memory:").expect("Failed to open new db");
    let imported = BackupManager::import_from_json(&mut db_new, path).unwrap();
    assert_eq!(imported, 2);
    assert_eq!(db_new.list_recent(10).unwrap().len(), 2);

    let _ = std::fs::remove_file(path);
}

#[test]
fn test_window_placer_clamping() {
    let mon = Rect { x: 0, y: 0, width: 1920, height: 1080 };

    // Standard placement
    let p1 = Point { x: 100, y: 100 };
    let pos1 = WindowPlacer::compute_position(p1, (420, 520), mon, 10);
    assert_eq!(pos1, Point { x: 108, y: 108 });

    // Edge overflow placement (clamped & flipped)
    let p2 = Point { x: 1900, y: 1050 };
    let pos2 = WindowPlacer::compute_position(p2, (420, 520), mon, 10);
    assert!(pos2.x + 420 <= 1920 - 10);
    assert!(pos2.y + 520 <= 1080 - 10);
}

#[test]
fn test_localized_emoji_search_indonesian_and_english() {
    let idx = GlyphIndex::load_embedded();

    // Indonesian words resolve through the bundled dictionary.
    let sedih = idx.search("emoji", "sedih", "en,id", 0, 24);
    assert!(!sedih.is_empty(), "sedih should match crying/sad emoji");
    assert!(sedih.iter().any(|g| {
        let blob = format!("{} {}", g.name, g.keywords);
        blob.contains("sad") || blob.contains("cry") || blob.contains("pensive") || blob.contains("disappointed")
    }));

    let marah = idx.search("emoji", "marah", "en,id", 0, 24);
    assert!(!marah.is_empty(), "marah should match angry emoji");

    // English still works through Unicode names directly.
    let angry = idx.search("emoji", "angry", "en,id", 0, 24);
    assert!(!angry.is_empty());

    // Disabling Indonesian must drop the alias-only results.
    let without_id = idx.search("emoji", "sedih", "en", 0, 24);
    assert!(without_id.is_empty(), "sedih is not an English token");

    // Empty query pages the whole dataset.
    let page = idx.search("emoji", "", "en,id", 0, 10);
    assert_eq!(page.len(), 10);
}

#[test]
fn test_symbol_search_and_glyph_paging_offsets() {
    let idx = GlyphIndex::load_embedded();
    assert_eq!(idx.emoji_count(), idx.meta().counts.entries);
    assert_eq!(idx.symbol_count(), 1073);

    let arrows = idx.search("symbol", "panah", "en,id", 0, 50);
    assert!(!arrows.is_empty(), "panah should match arrow symbols");

    // Paging must not overlap and must terminate on the dataset tail.
    let first = idx.search("emoji", "", "en,id", 0, 100);
    let second = idx.search("emoji", "", "en,id", 100, 100);
    assert_eq!(first.len(), 100);
    assert_eq!(second.len(), 100);
    assert_ne!(first[0].char, second[0].char);

    // The browse grid excludes tone variants; paging must still cover every
    // base glyph exactly once and stop at the tail.
    let bases = idx.emoji_base_count();
    let tail = idx.search("emoji", "", "en,id", bases - 10, 100);
    assert_eq!(tail.len(), 10);
    assert!(idx.search("emoji", "", "en,id", bases, 100).is_empty());
}

#[test]
fn test_history_pages_are_disjoint_and_complete() {
    use std::collections::HashSet;
    let mut db = Database::open(":memory:").unwrap();
    for i in 0..25 {
        // same-second inserts: ordering must still be total across pages
        db.insert_or_touch("text/plain", format!("row {i}").as_bytes(), Some(&format!("row {i}"))).unwrap();
    }
    let mut seen = HashSet::new();
    let mut offset = 0;
    loop {
        let page = db.list_recent_page(10, offset).unwrap();
        if page.is_empty() {
            break;
        }
        for item in &page {
            assert!(seen.insert(item.id.unwrap()), "row repeated across pages");
        }
        offset += page.len();
    }
    assert_eq!(seen.len(), 25);
    assert_eq!(db.list_recent_page(10, 20).unwrap().len(), 5);
    assert!(db.list_recent_page(10, 25).unwrap().is_empty());
}

#[test]
fn test_upsert_returns_the_existing_row_id() {
    let mut db = Database::open(":memory:").unwrap();
    let first = db.insert_or_touch("text/plain", b"same", Some("same")).unwrap();
    let other = db.insert_or_touch("text/plain", b"other", Some("other")).unwrap();
    let again = db.insert_or_touch("text/plain", b"same", Some("same")).unwrap();
    assert_ne!(first.id, other.id);
    assert_eq!(first.id, again.id, "conflict branch must report the original row id");
}

#[test]
fn test_fts_follows_text_and_survives_pin_toggles() {
    let mut db = Database::open(":memory:").unwrap();
    let item = db.insert_or_touch("text/plain", b"needle haystack", Some("needle haystack")).unwrap();
    db.toggle_pin(item.id.unwrap()).unwrap();
    db.move_to_top(item.id.unwrap()).unwrap();
    assert_eq!(db.search("needle*", 10).unwrap().len(), 1);
    db.delete_entry(item.id.unwrap()).unwrap();
    assert!(db.search("needle*", 10).unwrap().is_empty());
}
