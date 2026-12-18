#include "core/library.hpp"

#include "core/metadata.hpp"

#include <algorithm>
#include <cctype>
#include <map>

Library::~Library() {
  // Wait for a running scan so the thread never touches freed memory.
  if (thread_.joinable()) thread_.join();
}

void Library::setNotify(Notify cb) {
  notify_ = std::move(cb);
}

void Library::scanAsync(std::filesystem::path root) {
  if (scanning_) return;
  scanning_ = true;
  files_found_ = 0;
  if (thread_.joinable()) thread_.join();
  thread_ = std::thread([this, root = std::move(root)] {
    scan(root);
    scanning_ = false;
    if (notify_) notify_();
  });
}

void Library::scanSync(const std::filesystem::path& root) {
  scanning_ = true;
  scan(root);
  scanning_ = false;
}

static std::string norm(const std::string& s) {
  return lower_ascii(s);
}

static std::string fallback_title(const std::filesystem::path& p) {
  std::string stem = p.stem().string();
  // Strip leading "NN - " / "NN." patterns for a nicer fallback title.
  size_t i = 0;
  while (i < stem.size() && isdigit((unsigned char)stem[i])) ++i;
  if (i > 0 && i < stem.size() &&
      (stem[i] == ' ' || stem[i] == '.' || stem[i] == '-') &&
      i + 1 < stem.size()) {
    size_t j = i;
    while (j < stem.size() && (stem[j] == ' ' || stem[j] == '.' || stem[j] == '-')) ++j;
    if (j < stem.size()) stem = stem.substr(j);
  }
  return stem;
}

void Library::scan(const std::filesystem::path& root) {
  // 1. Collect audio files (skip hidden directories).
  std::vector<std::filesystem::path> files;
  std::error_code ec;
  std::filesystem::recursive_directory_iterator it(
      root, std::filesystem::directory_options::skip_permission_denied, ec);
  std::filesystem::recursive_directory_iterator end;
  while (!ec && it != end) {
    const auto& entry = *it;
    if (entry.is_directory(ec)) {
      if (ec) { ec.clear(); it.increment(ec); continue; }
      std::string name = entry.path().filename().string();
      if (!name.empty() && name[0] == '.') it.disable_recursion_pending();
    } else if (entry.is_regular_file(ec)) {
      ec.clear();
      if (is_audio_file(entry.path())) {
        files.push_back(entry.path());
        files_found_ = (int)files.size();
      }
    }
    ec.clear();
    it.increment(ec);
  }
  if (!files.empty() && files.front().parent_path() != root) {
    // keep natural order
  }
  std::sort(files.begin(), files.end());

  // 2. Read metadata, group by parent directory.
  struct Entry {
    std::filesystem::path path;
    TrackMeta meta;
  };
  std::map<std::filesystem::path, std::vector<Entry>> by_dir;
  for (const auto& f : files) {
    Entry e{f, read_meta(f)};
    by_dir[f.parent_path()].push_back(std::move(e));
  }

  // 3. Split each directory group by album tag (hybrid mode).
  std::vector<std::shared_ptr<Album>> albums;
  for (auto& [dir, entries] : by_dir) {
    const bool in_root = (dir == root);
    // group key: explicit album tag, or the directory itself.
    std::map<std::string, int> group_index;
    std::vector<Album> groups;
    for (auto& e : entries) {
      std::string key;
      if (e.meta.has_album_tag)
        key = "tag:" + norm(e.meta.album);
      else
        key = "dir:" + dir.string();
      auto found = group_index.find(key);
      if (found == group_index.end()) {
        found = group_index.emplace(key, (int)groups.size()).first;
        Album a;
        if (e.meta.has_album_tag) {
          a.title = e.meta.album;
        } else {
          a.title = in_root ? "Unknown Album" : dir.filename().string();
        }
        groups.push_back(std::move(a));
      }
      groups[found->second].dir = dir;
      Track t;
      t.path = e.path;
      t.title = e.meta.title.empty() ? fallback_title(e.path) : e.meta.title;
      t.artist = e.meta.artist;
      t.number = e.meta.track_no;
      t.seconds = e.meta.seconds;
      groups[found->second].tracks.push_back(std::move(t));
    }
    // Fill album artist: first non-empty track artist.
    for (auto& a : groups) {
      for (const auto& t : a.tracks) {
        if (!t.artist.empty()) { a.artist = t.artist; break; }
      }
      if (a.artist.empty()) a.artist = "Unknown Artist";
      // Sort tracks: known numbers first (by number, then title), then unknown
      // by filename.
      std::stable_sort(a.tracks.begin(), a.tracks.end(),
                       [](const Track& a, const Track& b) {
                         if (a.number > 0 && b.number > 0 && a.number != b.number)
                           return a.number < b.number;
                         if ((a.number > 0) != (b.number > 0)) return a.number > 0;
                         if (a.title != b.title) return a.title < b.title;
                         return a.path.string() < b.path.string();
                       });
      albums.push_back(std::make_shared<Album>(std::move(a)));
    }
  }

  // 4. Sort albums by artist, then title (case-insensitive).
  std::sort(albums.begin(), albums.end(),
            [](const std::shared_ptr<Album>& a, const std::shared_ptr<Album>& b) {
              std::string aa = norm(a->artist), ba = norm(b->artist);
              if (aa != ba) return aa < ba;
              std::string at = norm(a->title), bt = norm(b->title);
              if (at != bt) return at < bt;
              return a->dir.string() < b->dir.string();
            });

  // 5. Disambiguate duplicates (e.g. the same album as ALAC and FLAC in two
  // directories): show the directory name in the label.
  std::map<std::string, int> dup_count;
  for (const auto& a : albums)
    dup_count[norm(a->artist) + "|" + norm(a->title)]++;
  for (auto& a : albums) {
    const std::string key = norm(a->artist) + "|" + norm(a->title);
    if (dup_count[key] > 1) {
      std::string d = a->dir.filename().string();
      a->label =
          a->title + "  [" + (d.empty() ? a->dir.string() : d) + "]";
    } else {
      a->label = a->title;
    }
  }

  albums_.assign(albums.begin(), albums.end());
}
