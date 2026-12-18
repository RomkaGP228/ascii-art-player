#pragma once

#include "core/types.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

// Scans a music folder and groups files into albums.
//
// Hybrid strategy: a directory is the base unit; files inside one directory
// that carry distinct album tags are split into separate albums; loose files
// in the scan root are grouped by their album tag into virtual albums.
class Library {
 public:
  using Notify = std::function<void()>;

  ~Library();

  void setNotify(Notify cb);

  // Background scan; albums() keeps old contents until the new scan finishes.
  void scanAsync(std::filesystem::path root);
  void scanSync(const std::filesystem::path& root);

  bool scanning() const { return scanning_; }
  int filesFound() const { return files_found_; }

  const std::vector<AlbumPtr>& albums() const { return albums_; }

 private:
  void scan(const std::filesystem::path& root);

  std::vector<AlbumPtr> albums_;
  std::thread thread_;
  std::atomic<bool> scanning_{false};
  std::atomic<int> files_found_{0};
  Notify notify_;
};
