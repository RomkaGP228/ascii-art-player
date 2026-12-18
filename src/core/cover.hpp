#pragma once

#include "core/asciiart.hpp"
#include "core/types.hpp"

#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

// Album cover art -> ASCII, entirely in RAM. Nothing is ever written to disk:
// raw images and their ASCII conversions live in small LRU caches.
class CoverCache {
 public:
  using Notify = std::function<void()>;

  CoverCache() = default;
  ~CoverCache();

  CoverCache(const CoverCache&) = delete;
  CoverCache& operator=(const CoverCache&) = delete;

  void setNotify(Notify cb);

  // Returns the ASCII cover if it is cached, otherwise queues a background
  // build and returns nullptr (caller draws a placeholder; a notify fires
  // when it becomes ready).
  std::shared_ptr<const AsciiImage> get(const AlbumPtr& album, int w, int h,
                                        bool color);

  // Synchronous build (used by --render-test).
  std::shared_ptr<const AsciiImage> buildNow(const Album& album, int w, int h,
                                             bool color);

  void clear();

 private:
  struct Job {
    AlbumPtr album;
    std::string key;
    int w = 0, h = 0;
    bool color = false;
  };

  std::string keyFor(const Album& a, int w, int h, bool color) const;
  std::shared_ptr<const AsciiImage> build(const Album& a, int w, int h,
                                          bool color);
  // Raw cover bytes (embedded tag picture, else an image file in the album
  // directory). Cached, including negative results.
  std::optional<std::vector<unsigned char>> fetchRaw(const Album& a);
  std::optional<std::vector<unsigned char>> rawFromDirectory(
      const std::filesystem::path& dir) const;

  void ensureWorker();
  void workerLoop();

  std::mutex mu_;
  std::deque<Job> jobs_;
  std::string queued_keys_;  // '\n'-joined, cheap dedupe
  std::condition_variable cv_;
  bool quit_ = false;

  std::deque<std::pair<std::string, std::shared_ptr<const AsciiImage>>> cache_;
  std::deque<
      std::pair<std::string, std::optional<std::vector<unsigned char>>>>
      raw_cache_;

  std::thread worker_;
  bool worker_started_ = false;
  Notify notify_;
};
