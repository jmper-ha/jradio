#include "file_browser.h"

#include <stdlib.h>
#include <string.h>

static char ascii_lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

static int compare_names(const char *left, const char *right)
{
    for (size_t i = 0U;; ++i) {
        const unsigned char a = (unsigned char)ascii_lower(left[i]);
        const unsigned char b = (unsigned char)ascii_lower(right[i]);
        if (a != b) return a < b ? -1 : 1;
        if (a == '\0') return 0;
    }
}

static const char *extension_of(const char *name)
{
    const char *dot = NULL;
    for (const char *c = name; *c != '\0'; ++c) {
        if (*c == '.') dot = c;
    }
    // A leading dot is the hidden-file marker, not an extension separator.
    return (dot == NULL || dot == name) ? NULL : dot + 1;
}

static bool extension_equals(const char *extension, const char *expected)
{
    return compare_names(extension, expected) == 0;
}

file_browser_format_t file_browser_format_from_name(const char *name)
{
    if (name == NULL) return FILE_BROWSER_FORMAT_NONE;
    const char *extension = extension_of(name);
    if (extension == NULL) return FILE_BROWSER_FORMAT_NONE;
    if (extension_equals(extension, "mp3")) return FILE_BROWSER_FORMAT_MP3;
    if (extension_equals(extension, "aac")) return FILE_BROWSER_FORMAT_AAC;
    if (extension_equals(extension, "adts")) return FILE_BROWSER_FORMAT_AAC;
    if (extension_equals(extension, "flac")) return FILE_BROWSER_FORMAT_FLAC;
    if (extension_equals(extension, "ogg")) return FILE_BROWSER_FORMAT_OGG_FLAC;
    if (extension_equals(extension, "oga")) return FILE_BROWSER_FORMAT_OGG_FLAC;
    if (extension_equals(extension, "wav")) return FILE_BROWSER_FORMAT_WAV;
    return FILE_BROWSER_FORMAT_NONE;
}

const char *file_browser_format_name(file_browser_format_t format)
{
    switch (format) {
    case FILE_BROWSER_FORMAT_MP3: return "MP3";
    case FILE_BROWSER_FORMAT_AAC: return "AAC";
    case FILE_BROWSER_FORMAT_FLAC: return "FLAC";
    case FILE_BROWSER_FORMAT_OGG_FLAC: return "OGG";
    case FILE_BROWSER_FORMAT_WAV: return "WAV";
    case FILE_BROWSER_FORMAT_NONE:
    default: return "";
    }
}

const char *file_browser_entry_type_label(const file_browser_entry_t *entry)
{
    if (entry == NULL) return "";
    if (entry->kind == FILE_BROWSER_ENTRY_PLAYLIST) {
        // Read back off the name rather than stored: it is two bytes of state
        // in every one of the 256 entries to save a call made only while a row
        // is being drawn.
        return playlist_file_kind_name(playlist_file_kind_from_name(entry->name));
    }
    return file_browser_format_name(entry->format);
}

const char *file_browser_display_name(const char *name)
{
    if (name == NULL) return "";
    const char *slash = strrchr(name, '/');
    return slash == NULL ? name : slash + 1;
}

bool file_browser_name_is_hidden(const char *name)
{
    return name == NULL || name[0] == '\0' || name[0] == '.';
}

void file_browser_dir_init(file_browser_dir_t *dir, file_browser_entry_t *storage,
                          size_t capacity, const char *path)
{
    if (dir == NULL) return;
    dir->entries = storage;
    dir->capacity = storage != NULL ? capacity : 0U;
    dir->count = 0U;
    dir->dropped_full = 0U;
    dir->dropped_long_name = 0U;
    dir->dropped_unplayable = 0U;
    dir->listing = FILE_BROWSER_LISTING_DIRECTORY;
    dir->path[0] = '\0';
    if (path != NULL && strlen(path) < sizeof(dir->path)) {
        // strcpy is safe here precisely because of the length test above; an
        // over-long mount path is a programming error, not user data.
        strcpy(dir->path, path);
    }
}

void file_browser_dir_init_playlist(file_browser_dir_t *dir, file_browser_entry_t *storage,
                                   size_t capacity, const char *path)
{
    file_browser_dir_init(dir, storage, capacity, path);
    if (dir != NULL) dir->listing = FILE_BROWSER_LISTING_PLAYLIST;
}

bool file_browser_dir_add(file_browser_dir_t *dir, const char *name,
                         file_browser_entry_kind_t kind)
{
    if (dir == NULL || dir->entries == NULL || file_browser_name_is_hidden(name)) {
        return false;
    }
    file_browser_format_t format = FILE_BROWSER_FORMAT_NONE;
    if (kind == FILE_BROWSER_ENTRY_FILE) {
        /* A playlist is offered even though no decoder will ever see it: what
         * it opens is a list, and that is decided here, from the name, so that
         * a caller reading a directory does not have to know the difference. */
        if (playlist_file_kind_from_name(name) != PLAYLIST_FILE_NONE) {
            kind = FILE_BROWSER_ENTRY_PLAYLIST;
        } else {
            format = file_browser_format_from_name(name);
            if (format == FILE_BROWSER_FORMAT_NONE) return false;
        }
    }
    const size_t length = strlen(name);
    if (length >= FILE_BROWSER_NAME_MAX_LEN) {
        ++dir->dropped_long_name;
        return false;
    }
    if (dir->count >= dir->capacity) {
        ++dir->dropped_full;
        return false;
    }
    file_browser_entry_t *entry = &dir->entries[dir->count];
    memcpy(entry->name, name, length + 1U);
    entry->kind = kind;
    entry->format = format;
    entry->cue_track = 0U;
    entry->cue_sheet = 0U;
    entry->cue_start_frames = 0U;
    entry->cue_end_frames = 0U;
    ++dir->count;
    return true;
}

bool file_browser_dir_add_cue_track(file_browser_dir_t *dir, const char *reference,
                                    uint8_t number, uint32_t start_frames, uint32_t end_frames)
{
    if (dir == NULL || reference == NULL) return false;
    /* A sheet names an .ape or a .wv as readily as a .flac; neither plays
     * here, and the track is one the user asked for and will not get. */
    if (file_browser_format_from_name(reference) == FILE_BROWSER_FORMAT_NONE) {
        ++dir->dropped_unplayable;
        return false;
    }
    if (!file_browser_dir_add(dir, reference, FILE_BROWSER_ENTRY_FILE)) return false;
    file_browser_entry_t *entry = &dir->entries[dir->count - 1U];
    entry->cue_track = number;
    entry->cue_sheet = 1U;
    entry->cue_start_frames = start_frames;
    entry->cue_end_frames = end_frames;
    return true;
}

// Compares up to the extension's dot, ASCII case folded: FAT names are.
static bool same_stem(const char *left, const char *right)
{
    const char *left_dot = strrchr(left, '.');
    const char *right_dot = strrchr(right, '.');
    const size_t left_length = left_dot != NULL ? (size_t)(left_dot - left) : strlen(left);
    const size_t right_length = right_dot != NULL ? (size_t)(right_dot - right) : strlen(right);
    if (left_length != right_length) return false;
    for (size_t i = 0U; i < left_length; ++i) {
        if (ascii_lower(left[i]) != ascii_lower(right[i])) return false;
    }
    return true;
}

static size_t find_cue_file(const file_browser_dir_t *dir, const char *reference)
{
    // A directory row is a bare name; a reference through folders is left
    // for the sheet's own listing to open.
    if (strchr(reference, '/') != NULL) return dir->count;
    size_t stem_match = dir->count;
    for (size_t i = 0U; i < dir->count; ++i) {
        const file_browser_entry_t *entry = &dir->entries[i];
        if (entry->kind != FILE_BROWSER_ENTRY_FILE || entry->cue_track != 0U) continue;
        if (compare_names(entry->name, reference) == 0) return i;
        if (stem_match == dir->count && same_stem(entry->name, reference)) stem_match = i;
    }
    return stem_match;
}

size_t file_browser_dir_expand_cue(file_browser_dir_t *dir, size_t cue_index,
                                   const cue_sheet_t *sheet, uint8_t sheet_id)
{
    if (dir == NULL || dir->entries == NULL || sheet == NULL || sheet_id == 0U ||
        dir->listing != FILE_BROWSER_LISTING_DIRECTORY || cue_index >= dir->count ||
        dir->entries[cue_index].kind != FILE_BROWSER_ENTRY_PLAYLIST) {
        return 0U;
    }
    const size_t old_count = dir->count;
    size_t files[CUE_SHEET_FILES_MAX];
    bool found = false;
    for (size_t f = 0U; f < CUE_SHEET_FILES_MAX; ++f) {
        files[f] = f < sheet->file_count ? find_cue_file(dir, sheet->files[f]) : old_count;
        found = found || files[f] < old_count;
    }
    if (!found) return 0U;

    size_t added = 0U;
    size_t unplayable = 0U;
    size_t full = 0U;
    for (size_t t = 0U; t < sheet->track_count; ++t) {
        const cue_sheet_track_t *track = &sheet->tracks[t];
        const size_t file = track->file < CUE_SHEET_FILES_MAX ? files[track->file] : old_count;
        if (file >= old_count) {
            ++unplayable;
            continue;
        }
        if (dir->count >= dir->capacity) {
            ++full;
            continue;
        }
        // The row takes the file's name as the directory has it, and its
        // format, not the sheet's idea of either.
        file_browser_entry_t *entry = &dir->entries[dir->count++];
        *entry = dir->entries[file];
        entry->cue_track = track->number;
        entry->cue_sheet = sheet_id;
        entry->cue_start_frames = track->start_frames;
        entry->cue_end_frames = cue_sheet_track_end_frames(sheet, t);
        ++added;
    }
    if (added == 0U) {
        dir->count = old_count;
        return 0U;
    }
    dir->dropped_unplayable += unplayable;
    dir->dropped_full += full;

    size_t kept = 0U;
    for (size_t row = 0U; row < dir->count; ++row) {
        bool drop = row == cue_index;
        for (size_t f = 0U; !drop && row < old_count && f < CUE_SHEET_FILES_MAX; ++f) {
            drop = files[f] == row;
        }
        if (drop) continue;
        if (kept != row) dir->entries[kept] = dir->entries[row];
        ++kept;
    }
    dir->count = kept;
    return added;
}

/* Directories, then playlists, then tracks: the two kinds that open something
 * sit above the ones that play, and a drive whose root holds one playlist and
 * a hundred files does not bury it. Not the enum order - PLAYLIST was appended
 * to that so the values already stored anywhere kept their meaning. */
static int kind_rank(file_browser_entry_kind_t kind)
{
    switch (kind) {
    case FILE_BROWSER_ENTRY_DIRECTORY: return 0;
    case FILE_BROWSER_ENTRY_PLAYLIST: return 1;
    case FILE_BROWSER_ENTRY_FILE:
    default: return 2;
    }
}

static int compare_entries(const void *left, const void *right)
{
    const file_browser_entry_t *a = (const file_browser_entry_t *)left;
    const file_browser_entry_t *b = (const file_browser_entry_t *)right;
    if (kind_rank(a->kind) != kind_rank(b->kind)) {
        return kind_rank(a->kind) < kind_rank(b->kind) ? -1 : 1;
    }
    const int by_name = compare_names(a->name, b->name);
    // Case-insensitive comparison makes "Track.mp3" and "track.mp3" equal, and
    // qsort is not stable, so fall back to a bytewise compare to keep the order
    // reproducible across listings of the same directory.
    return by_name != 0 ? by_name : strcmp(a->name, b->name);
}

void file_browser_dir_sort(file_browser_dir_t *dir)
{
    if (dir == NULL || dir->entries == NULL || dir->count < 2U) return;
    qsort(dir->entries, dir->count, sizeof(dir->entries[0]), compare_entries);
}

size_t file_browser_dir_count(const file_browser_dir_t *dir)
{
    return dir == NULL ? 0U : dir->count;
}

const file_browser_entry_t *file_browser_dir_entry(const file_browser_dir_t *dir, size_t index)
{
    if (dir == NULL || dir->entries == NULL || index >= dir->count) return NULL;
    return &dir->entries[index];
}

size_t file_browser_dir_find(const file_browser_dir_t *dir, const char *name)
{
    const size_t count = file_browser_dir_count(dir);
    if (name == NULL || name[0] == '\0') return count;
    for (size_t index = 0U; index < count; ++index) {
        const file_browser_entry_t *entry = file_browser_dir_entry(dir, index);
        /* Exact match, not the case-insensitive compare the sort uses: this
         * answers "is the very same file still here", and on a FAT volume two
         * names differing only in case are the same file anyway. */
        if (entry != NULL && strcmp(entry->name, name) == 0) return index;
    }
    return count;
}

size_t file_browser_dir_next_file(const file_browser_dir_t *dir, size_t from)
{
    if (dir == NULL) return 0U;
    for (size_t i = from; i < dir->count; ++i) {
        if (dir->entries[i].kind == FILE_BROWSER_ENTRY_FILE) return i;
    }
    return dir->count;
}

size_t file_browser_dir_previous_file(const file_browser_dir_t *dir, size_t before)
{
    if (dir == NULL) return 0U;
    /* "None" is the entry count, the same answer next_file gives when it runs
     * out - so a caller that stops on "not a valid index" stops at either end
     * of the directory without knowing which end it hit. */
    size_t index = before < dir->count ? before : dir->count;
    while (index > 0U) {
        --index;
        if (dir->entries[index].kind == FILE_BROWSER_ENTRY_FILE) return index;
    }
    return dir->count;
}

/* A path is a mount root when it names a volume and nothing inside it:
 * "/usb0" and "/sd0" are roots, "/usb0/Music" is not.
 *
 * Written as "one slash, at the front" rather than compared against a list of
 * mount points, so that nothing here has to know which volumes the device has.
 * Browsing up out of a root then fails for the right reason - there is no
 * second slash to cut the path at. */
bool file_browser_path_is_root(const char *path)
{
    return path != NULL && path[0] == '/' && path[1] != '\0' &&
           strchr(path + 1, '/') == NULL;
}

bool file_browser_path_volume_root(const char *path, char *out, size_t out_size)
{
    if (path == NULL || out == NULL || out_size == 0U || path[0] != '/' ||
        path[1] == '\0') {
        return false;
    }
    const char *slash = strchr(path + 1, '/');
    const size_t length = slash == NULL ? strlen(path) : (size_t)(slash - path);
    if (length + 1U > out_size) return false;
    memcpy(out, path, length);
    out[length] = '\0';
    return true;
}

bool file_browser_path_on_volume(const char *path, const char *root)
{
    if (path == NULL || root == NULL) return false;
    const size_t length = strlen(root);
    return strncmp(path, root, length) == 0 &&
           (path[length] == '\0' || path[length] == '/');
}

static bool path_join(const char *path, size_t path_length, const char *name, char *out,
                      size_t out_size)
{
    const size_t name_length = strlen(name);
    if (path_length + 1U + name_length + 1U > out_size) return false;
    memcpy(out, path, path_length);
    out[path_length] = '/';
    memcpy(out + path_length + 1U, name, name_length + 1U);
    return true;
}

bool file_browser_path_child(const char *path, const char *name, char *out, size_t out_size)
{
    if (path == NULL || name == NULL || out == NULL || out_size == 0U) return false;
    // "." and ".." would walk out of the mount point; nothing above a volume
    // root is ours to browse.
    if (file_browser_name_is_hidden(name) || strchr(name, '/') != NULL) return false;
    return path_join(path, strlen(path), name, out, out_size);
}

bool file_browser_dir_path_for(const file_browser_dir_t *dir, const char *name, char *out,
                              size_t out_size)
{
    if (dir == NULL || name == NULL || out == NULL || out_size == 0U) return false;
    if (dir->listing != FILE_BROWSER_LISTING_PLAYLIST) {
        return file_browser_path_child(dir->path, name, out, out_size);
    }
    // Checked here as well as where the line was parsed: this is the point
    // where a reference becomes a path something will be opened at.
    if (!playlist_file_reference_is_safe(name)) return false;
    if (name[0] == '/') {
        // A playlist may write the whole path. Nothing resolves it - it is
        // already one - but it still has to fit.
        const size_t length = strlen(name);
        if (length + 1U > out_size) return false;
        memcpy(out, name, length + 1U);
        return true;
    }
    /* The reference is relative to the directory the playlist file is in, so
     * that is what dir->path is cut back to. A playlist directly under a
     * volume root gives the root itself ("/usb0/list.m3u" -> "/usb0"); a path
     * with no directory above it is not on any volume and opens nothing. */
    const char *slash = strrchr(dir->path, '/');
    if (slash == NULL || slash == dir->path) return false;
    return path_join(dir->path, (size_t)(slash - dir->path), name, out, out_size);
}

bool file_browser_path_parent(const char *path, char *out, size_t out_size)
{
    if (path == NULL || out == NULL || out_size == 0U || file_browser_path_is_root(path)) {
        return false;
    }
    const char *slash = strrchr(path, '/');
    if (slash == NULL || slash == path) return false;
    const size_t length = (size_t)(slash - path);
    if (length + 1U > out_size) return false;
    memcpy(out, path, length);
    out[length] = '\0';
    return true;
}

file_browser_walk_t file_browser_dir_walk(const file_browser_dir_t *dir, const char *after,
                                          size_t *index, char *path, size_t path_size)
{
    if (dir == NULL || index == NULL || path == NULL || path_size == 0U ||
        dir->listing == FILE_BROWSER_LISTING_PLAYLIST) {
        return FILE_BROWSER_WALK_END;
    }
    if (after == NULL) {
        const size_t first = file_browser_dir_next_file(dir, 0U);
        if (first < dir->count) {
            *index = first;
            return FILE_BROWSER_WALK_PLAY;
        }
    }
    // Folders sort first, so the walk over them stops at the first row that
    // is not one.
    for (size_t i = 0U; i < dir->count; ++i) {
        const file_browser_entry_t *entry = &dir->entries[i];
        if (entry->kind != FILE_BROWSER_ENTRY_DIRECTORY) break;
        if (after != NULL && after[0] != '\0') {
            // The sort's tie-break too, or of "Live" and "live" the second
            // would never be reached.
            int order = compare_names(entry->name, after);
            if (order == 0) order = strcmp(entry->name, after);
            if (order <= 0) continue;
        }
        // A name that will not make a path is passed over rather than ending
        // the walk: the folders after it are still there to play.
        if (file_browser_path_child(dir->path, entry->name, path, path_size)) {
            return FILE_BROWSER_WALK_DOWN;
        }
    }
    return file_browser_path_parent(dir->path, path, path_size) ? FILE_BROWSER_WALK_UP
                                                                  : FILE_BROWSER_WALK_END;
}

file_browser_walk_t file_browser_dir_walk_back(const file_browser_dir_t *dir, const char *before,
                                               size_t *index, char *path, size_t path_size)
{
    if (dir == NULL || index == NULL || path == NULL || path_size == 0U ||
        dir->listing == FILE_BROWSER_LISTING_PLAYLIST) {
        return FILE_BROWSER_WALK_END;
    }
    if (before == NULL || before[0] != '\0') {
        // The folders from the last, down to the one before `before`.
        size_t folders = 0U;
        while (folders < dir->count && dir->entries[folders].kind == FILE_BROWSER_ENTRY_DIRECTORY) {
            ++folders;
        }
        for (size_t i = folders; i > 0U; --i) {
            const file_browser_entry_t *entry = &dir->entries[i - 1U];
            if (before != NULL) {
                int order = compare_names(entry->name, before);
                if (order == 0) order = strcmp(entry->name, before);
                if (order >= 0) continue;
            }
            if (file_browser_path_child(dir->path, entry->name, path, path_size)) {
                return FILE_BROWSER_WALK_DOWN;
            }
        }
        // Its folders are behind: its own tracks, which come before them.
        const size_t last = file_browser_dir_previous_file(dir, dir->count);
        if (last < dir->count) {
            *index = last;
            return FILE_BROWSER_WALK_PLAY;
        }
    }
    return file_browser_path_parent(dir->path, path, path_size) ? FILE_BROWSER_WALK_UP
                                                                  : FILE_BROWSER_WALK_END;
}
