#include "audio/spectrum.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fftw3.h>

namespace {
// Log-spaced band edges (Hz) shared by all Spectrum instances.
struct BandSetup {
  int lo_bin[64];
  int hi_bin[64];
  BandSetup() {
    const float bin_hz = (float)Spectrum::kRate / (float)Spectrum::kFft;
    for (int b = 0; b < Spectrum::kInternalBands; ++b) {
      float f0 = 40.0f * powf(14000.0f / 40.0f, (float)b / 64.0f);
      float f1 = 40.0f * powf(14000.0f / 40.0f, (float)(b + 1) / 64.0f);
      int i0 = std::max(1, (int)floorf(f0 / bin_hz));
      int i1 = std::max(i0, (int)ceilf(f1 / bin_hz));
      lo_bin[b] = std::min(i0, 511);
      hi_bin[b] = std::min(i1, 511);
    }
  }
};
const BandSetup& bands() {
  static const BandSetup s;
  return s;
}

// FFTW wants the arrays it planned with; keep them as stable statics.
float g_fft_in[1024];
fftwf_complex g_fft_out[513];
float g_hann[1024];
bool g_hann_ready = false;
fftwf_plan fft_plan() {
  static fftwf_plan plan =
      fftwf_plan_dft_r2c_1d(1024, g_fft_in, g_fft_out, FFTW_ESTIMATE);
  return plan;
}
void ensure_hann() {
  if (g_hann_ready) return;
  for (int i = 0; i < 1024; ++i)
    g_hann[i] = 0.5f * (1.0f - cosf(2.0f * (float)M_PI * i / 1023.0f));
  g_hann_ready = true;
}
}  // namespace

Spectrum::~Spectrum() {
  stop();
}

void Spectrum::start(const std::string& path, double atSec) {
  stop();

  int fds[2];
  if (pipe(fds) != 0) return;

  pid_t pid = fork();
  if (pid < 0) {
    ::close(fds[0]);
    ::close(fds[1]);
    return;
  }
  if (pid == 0) {
    ::dup2(fds[1], STDOUT_FILENO);
    ::close(fds[0]);
    ::close(fds[1]);
    int devnull = ::open("/dev/null", O_WRONLY);
    if (devnull >= 0) {
      ::dup2(devnull, STDERR_FILENO);
      if (devnull > STDERR_FILENO) ::close(devnull);
    }
    std::string ss = std::to_string(atSec);
    execlp("ffmpeg", "ffmpeg", "-loglevel", "quiet", "-nostdin", "-ss",
           ss.c_str(), "-i", path.c_str(), "-vn", "-sn", "-dn", "-map",
           "0:a:0", "-ac", "1", "-ar", "24000", "-f", "f32le", "-",
           (char*)nullptr);
    _exit(127);
  }

  ::close(fds[1]);
  int flags = fcntl(fds[0], F_GETFL, 0);
  if (flags >= 0) fcntl(fds[0], F_SETFL, flags | O_NONBLOCK);

  {
    std::lock_guard<std::mutex> lock(mu_);
    fd_ = fds[0];
    pid_ = pid;
    start_ = atSec;
    dropped_ = 0;
    play_time_ = atSec;
    buf_.clear();
    smooth_.clear();
    peaks_.clear();
    last_levels_valid_ = false;
  }
  running_ = true;
  thread_ = std::thread([this] { reader(); });
}

void Spectrum::stop() {
  running_ = false;
  {
    // Close the pipe first: a blocked writer (ffmpeg) dies immediately.
    // Then SIGKILL (a graceful SIGTERM can hang on a full pipe) and reap.
    // All before join(), so the reader thread is guaranteed exitable.
    std::lock_guard<std::mutex> lock(mu_);
    if (fd_ >= 0) {
      ::close(fd_);
      fd_ = -1;
    }
    if (pid_ > 0) {
      ::kill(pid_, SIGKILL);
      ::waitpid(pid_, nullptr, 0);
      pid_ = -1;
    }
  }
  if (thread_.joinable()) thread_.join();
  std::lock_guard<std::mutex> lock(mu_);
  buf_.clear();
}

void Spectrum::reader() {
  std::vector<char> tmp(65536);
  while (running_) {
    struct pollfd p;
    p.fd = fd_;
    p.events = POLLIN;
    int r = ::poll(&p, 1, 100);
    if (!running_) break;
    if (r <= 0) continue;
    if (p.revents & (POLLERR | POLLNVAL)) break;
    if (!(p.revents & POLLIN)) {
      if (p.revents & POLLHUP) break;
      continue;
    }
    {
      // Backpressure: keep at most ~2s of decoded audio ahead of the playhead.
      // (Use the buffer's real front time: start_ + dropped_, never raw start_.)
      std::lock_guard<std::mutex> lock(mu_);
      const double back = start_ + (double)(dropped_ + buf_.size()) / kRate;
      if (back > play_time_ + 2.0) continue;
    }
    ssize_t n = ::read(fd_, tmp.data(), tmp.size());
    if (n == 0) {
      // ffmpeg exited (end of file): drop stale samples and finish.
      std::lock_guard<std::mutex> lock(mu_);
      buf_.clear();
      break;
    }
    if (n < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK) continue;
      break;
    }
    const size_t count = (size_t)n / sizeof(float);
    if (count == 0) continue;
    std::lock_guard<std::mutex> lock(mu_);
    const float* f = reinterpret_cast<const float*>(tmp.data());
    buf_.insert(buf_.end(), f, f + count);
  }
  // No reaping here: Spectrum::stop() closes the pipe, kills the child and
  // joins this thread, so this loop is guaranteed to exit.
}

void Spectrum::setPlayTime(double t) {
  std::lock_guard<std::mutex> lock(mu_);
  play_time_ = t;
  // Drop samples that are far behind the playhead (keep a little history so
  // the FFT window around the playhead is always available).
  const long long drop64 =
      (long long)((t - 0.4 - start_) * (double)kRate) - (long long)dropped_;
  if (drop64 > 0) {
    const size_t drop =
        (size_t)std::min<long long>(drop64, (long long)buf_.size());
    buf_.erase(buf_.begin(), buf_.begin() + (long)drop);
    dropped_ += drop;
  }
}

std::pair<std::vector<float>, std::vector<float>> Spectrum::levels(int count) {
  auto now = std::chrono::steady_clock::now();
  double dt = 0.1;
  if (last_levels_valid_) {
    dt = std::chrono::duration<double>(now - last_levels_call_).count();
    dt = std::clamp(dt, 0.0, 0.5);
  }
  last_levels_call_ = now;
  last_levels_valid_ = true;

  float raw[64] = {0};
  {
    std::lock_guard<std::mutex> lock(mu_);
    // Window ends at the playhead: buf_[i] holds time
    // start_ + (dropped_ + i)/kRate, so the playhead sits at index
    // (play_time_ - start_)*kRate - dropped_.
    const long long idx64 =
        (long long)((play_time_ - start_) * (double)kRate) - (long long)dropped_;
    if (idx64 > 0 && !buf_.empty()) {
      const int end = (int)std::min<long long>(idx64, (long long)buf_.size());
      const int begin = std::max(0, end - kFft);
      const int n = end - begin;
      if (n >= 256) {  // need enough data for a meaningful frame
        std::memset(g_fft_in, 0, sizeof(g_fft_in));
        std::copy_n(buf_.begin() + begin, n, g_fft_in + (kFft - n));
        ensure_hann();
        for (int i = 0; i < kFft; ++i) g_fft_in[i] *= g_hann[i];
        fftwf_execute(fft_plan());
      for (int b = 0; b < kInternalBands; ++b) {
        const int i0 = bands().lo_bin[b];
        const int i1 = bands().hi_bin[b];
        float m = 0;
        for (int i = i0; i <= i1 && i < kFft / 2; ++i) {
          const float re = g_fft_out[i][0];
          const float im = g_fft_out[i][1];
          m = std::max(m, sqrtf(re * re + im * im));
        }
        m /= (kFft / 4.0f);
        const float db = 20.0f * log10f(m + 1e-6f);
        raw[b] = std::clamp((db + 70.0f) / 70.0f, 0.0f, 1.0f);
      }
      }  // if (n >= 256)
    }
  }

  if ((int)smooth_.size() != kInternalBands) {
    smooth_.assign(kInternalBands, 0);
    peaks_.assign(kInternalBands, 0);
  }
  const float decay = expf(-(float)dt / 0.22f);
  const float peak_fall = (float)dt * 0.45f;
  for (int b = 0; b < kInternalBands; ++b) {
    smooth_[b] = std::max(raw[b], smooth_[b] * decay);
    peaks_[b] = std::max(peaks_[b] - peak_fall, smooth_[b]);
  }

  std::vector<float> out_levels(std::max(1, count), 0);
  std::vector<float> out_peaks(std::max(1, count), 0);
  const int n = (int)out_levels.size();
  for (int i = 0; i < n; ++i) {
    const float t = (float)i * kInternalBands / n;
    const int i0 = std::min(kInternalBands - 1, (int)t);
    const int i1 = std::min(kInternalBands - 1, i0 + 1);
    const float frac = t - i0;
    out_levels[i] = smooth_[i0] * (1 - frac) + smooth_[i1] * frac;
    out_peaks[i] = peaks_[i0] * (1 - frac) + peaks_[i1] * frac;
  }
  return {std::move(out_levels), std::move(out_peaks)};
}
