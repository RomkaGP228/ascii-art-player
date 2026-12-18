#include "core/cover.hpp"

#include "core/metadata.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

CoverCache::~CoverCache() {
  {
    std::lock_guard<std::mutex> lock(mu_);
    quit_ = true;
    cv_.notify_all();
  }
  if (worker_.joinable()) worker_.join();
}

void CoverCache::setNotify(Notify cb) {
  notify_ = std::move(cb);
}

std::string CoverCache::keyFor(const Album& a, int w, int h, bool color) const {
  std::string base = a.tracks.empty() ? a.dir.string()
                                      : a.tracks.front().path.string();
  return base + "|" + std::to_string(w) + "x" + std::to_string(h) +
         (color ? "|c" : "|m");
}

// ---- raw cover lookup ----------------------------------------------------

std::optional<std::vector<unsigned char>> CoverCache::rawFromDirectory(
    const std::filesystem::path& dir) const {
  static const char* kNames[] = {"cover.jpg", "cover.jpeg", "cover.png",
                                 "folder.jpg", "folder.png", "front.jpg",
                                 "front.png", "album.jpg", "albumart.jpg",
                                 "albumart.png"};
  for (const char* name : kNames) {
    std::filesystem::path p = dir / name;
    std::error_code ec;
    if (std::filesystem::exists(p, ec)) {
      std::ifstream in(p, std::ios::binary);
      if (in) {
        std::vector<unsigned char> data((std::istreambuf_iterator<char>(in)),
                                        std::istreambuf_iterator<char>());
        if (!data.empty()) return data;
      }
    }
  }
  // Fallback: first image file in the directory.
  std::vector<std::filesystem::path> found;
  std::error_code ec;
  for (std::filesystem::directory_iterator it(dir, ec), end; it != end && !ec;
       it.increment(ec)) {
    if (!it->is_regular_file(ec)) { ec.clear(); continue; }
    if (is_image_file(it->path())) found.push_back(it->path());
    ec.clear();
  }
  std::sort(found.begin(), found.end());
  for (const auto& p : found) {
    std::ifstream in(p, std::ios::binary);
    if (in) {
      std::vector<unsigned char> data((std::istreambuf_iterator<char>(in)),
                                      std::istreambuf_iterator<char>());
      if (!data.empty()) return data;
    }
  }
  return std::nullopt;
}

std::optional<std::vector<unsigned char>> CoverCache::fetchRaw(const Album& a) {
  const std::string key =
      a.tracks.empty() ? a.dir.string() : a.tracks.front().path.string();

  {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto it = raw_cache_.begin(); it != raw_cache_.end(); ++it) {
      if (it->first == key) {
        auto entry = *it;
        raw_cache_.erase(it);
        raw_cache_.push_front(std::move(entry));
        return raw_cache_.front().second;
      }
    }
  }

  std::optional<std::vector<unsigned char>> data;
  const int limit = std::min<int>((int)a.tracks.size(), 12);
  for (int i = 0; i < limit && !data; ++i) {
    if (auto cd = read_embedded_cover(a.tracks[i].path))
      data = std::move(cd->bytes);
  }
  if (!data) data = rawFromDirectory(a.dir);

  {
    std::lock_guard<std::mutex> lock(mu_);
    raw_cache_.push_front({key, data});
    if (raw_cache_.size() > 6) raw_cache_.resize(6);
  }
  return data;
}

// ---- ascii build ---------------------------------------------------------

std::shared_ptr<const AsciiImage> CoverCache::build(const Album& a, int w,
                                                    int h, bool color) {
  auto raw = fetchRaw(a);
  std::shared_ptr<AsciiImage> img = std::make_shared<AsciiImage>();
  if (raw && !raw->empty()) {
    int sw = 0, sh = 0, channels = 0;
    uint8_t* pixels = stbi_load_from_memory(raw->data(), (int)raw->size(), &sw,
                                            &sh, &channels, 3);
    if (pixels) {
      *img = rgb_to_ascii(pixels, sw, sh, w, h, color);
      stbi_image_free(pixels);
      return img;
    }
  }
  *img = ascii_placeholder(w, h);
  return img;
}

std::shared_ptr<const AsciiImage> CoverCache::buildNow(const Album& a, int w,
                                                       int h, bool color) {
  std::shared_ptr<const AsciiImage> img = build(a, w, h, color);
  std::lock_guard<std::mutex> lock(mu_);
  const std::string key = keyFor(a, w, h, color);
  for (auto it = cache_.begin(); it != cache_.end(); ++it)
    if (it->first == key) { cache_.erase(it); break; }
  cache_.push_front({key, img});
  if (cache_.size() > 48) cache_.resize(48);
  return img;
}

std::shared_ptr<const AsciiImage> CoverCache::get(const AlbumPtr& album, int w,
                                                  int h, bool color) {
  if (!album || w <= 0 || h <= 0) return nullptr;
  const std::string key = keyFor(*album, w, h, color);
  {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto it = cache_.begin(); it != cache_.end(); ++it) {
      if (it->first == key) {
        auto img = it->second;
        auto entry = *it;
        cache_.erase(it);
        cache_.push_front(std::move(entry));
        return img;
      }
    }
    // Not cached: queue a background build (dedupe by key).
    if (queued_keys_.find("\n" + key + "\n") == std::string::npos) {
      queued_keys_ += "\n" + key + "\n";
      jobs_.push_back({album, key, w, h, color});
      cv_.notify_one();
    }
  }
  ensureWorker();
  return nullptr;
}

void CoverCache::clear() {
  std::lock_guard<std::mutex> lock(mu_);
  cache_.clear();
}

// ---- worker --------------------------------------------------------------

void CoverCache::ensureWorker() {
  if (worker_started_) return;
  worker_started_ = true;
  worker_ = std::thread([this] { workerLoop(); });
}

void CoverCache::workerLoop() {
  while (true) {
    Job job;
    {
      std::unique_lock<std::mutex> lock(mu_);
      cv_.wait(lock, [this] { return quit_ || !jobs_.empty(); });
      if (quit_) return;
      job = std::move(jobs_.front());
      jobs_.pop_front();
      size_t pos = queued_keys_.find("\n" + job.key + "\n");
      if (pos != std::string::npos)
        queued_keys_.erase(pos, job.key.size() + 2);
    }
    auto img = build(*job.album, job.w, job.h, job.color);
    {
      std::lock_guard<std::mutex> lock(mu_);
      for (auto it = cache_.begin(); it != cache_.end(); ++it)
        if (it->first == job.key) { cache_.erase(it); break; }
      cache_.push_front({job.key, std::move(img)});
      if (cache_.size() > 48) cache_.resize(48);
    }
    if (notify_) notify_();
  }
}
