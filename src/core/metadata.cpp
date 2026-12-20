#include "core/metadata.hpp"

#include <algorithm>
#include <cctype>

#include <audioproperties.h>
#include <attachedpictureframe.h>
#include <fileref.h>
#include <flacfile.h>
#include <flacpicture.h>
#include <id3v2tag.h>
#include <mp4coverart.h>
#include <mp4file.h>
#include <mp4tag.h>
#include <mpegfile.h>
#include <tdebuglistener.h>
#include <oggfile.h>
#include <opusfile.h>
#include <tag.h>
#include <tpicturetype.h>
#include <vorbisfile.h>
#include <wavfile.h>
#include <xiphcomment.h>

std::string lower_ascii(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return (char)std::tolower(c); });
  return s;
}

bool is_audio_file(const std::filesystem::path& p) {
  static const char* kExt[] = {".mp3",    ".flac", ".ogg",  ".oga", ".opus",
                               ".wav",    ".m4a",  ".m4b",  ".mp4"};
  std::string e = lower_ascii(p.extension().string());
  for (const char* x : kExt)
    if (e == x) return true;
  return false;
}

bool is_image_file(const std::filesystem::path& p) {
  static const char* kExt[] = {".jpg", ".jpeg", ".png", ".bmp", ".gif"};
  std::string e = lower_ascii(p.extension().string());
  for (const char* x : kExt)
    if (e == x) return true;
  return false;
}

static std::string t2s(const TagLib::String& s) { return s.to8Bit(true); }

namespace {
// Swallows TagLib's warnings ("could not find a valid first MPEG frame...",
// "Moov Atom not found", ...) that would otherwise leak onto the TUI.
class SilentTagLibListener : public TagLib::DebugListener {
 public:
  void printMessage(const TagLib::String& msg) override { (void)msg; }
};
}  // namespace

void silence_taglib_warnings() {
  static SilentTagLibListener listener;
  TagLib::setDebugListener(&listener);
}

TrackMeta read_meta(const std::filesystem::path& p) {
  TrackMeta m;
  TagLib::FileRef f(p.c_str());
  if (f.isNull()) return m;
  if (const TagLib::Tag* tag = f.tag()) {
    m.title = t2s(tag->title());
    m.artist = t2s(tag->artist());
    m.album = t2s(tag->album());
    m.track_no = tag->track();
    m.has_album_tag = !tag->album().isEmpty();
  }
  if (const TagLib::AudioProperties* ap = f.audioProperties())
    m.seconds = ap->lengthInSeconds();
  return m;
}

static std::optional<CoverData> from_bytevector(const TagLib::ByteVector& b) {
  if (b.size() <= 0) return std::nullopt;
  CoverData c;
  c.bytes.assign(b.data(), b.data() + b.size());
  return c;
}

static std::optional<CoverData> from_id3v2(TagLib::ID3v2::Tag* tag) {
  if (!tag) return std::nullopt;
  const TagLib::List<TagLib::ID3v2::Frame*> frames = tag->frameList("APIC");
  for (const auto& frame : frames) {
    auto* pic = dynamic_cast<TagLib::ID3v2::AttachedPictureFrame*>(frame);
    if (!pic) continue;
    if (auto data = from_bytevector(pic->picture())) return data;
  }
  return std::nullopt;
}

// FLAC::Picture list shared by FLAC files and Xiph (Ogg Vorbis/Opus) comments.
static std::optional<CoverData> from_flac_pictures(
    const TagLib::List<TagLib::FLAC::Picture*>& pics) {
  const TagLib::FLAC::Picture* best = nullptr;
  for (const auto* p : pics) {
    if (!p || p->data().isEmpty()) continue;
    if (p->type() == TagLib::FLAC::Picture::FrontCover) { best = p; break; }
    if (!best) best = p;
  }
  if (!best) return std::nullopt;
  return from_bytevector(best->data());
}

std::optional<CoverData> read_embedded_cover(const std::filesystem::path& p) {
  const std::string ext = lower_ascii(p.extension().string());
  try {
    if (ext == ".mp3") {
      TagLib::MPEG::File f(p.c_str());
      return from_id3v2(f.ID3v2Tag());
    }
    if (ext == ".flac") {
      TagLib::FLAC::File f(p.c_str());
      return from_flac_pictures(f.pictureList());
    }
    if (ext == ".ogg" || ext == ".oga") {
      TagLib::Ogg::Vorbis::File f(p.c_str());
      if (auto* xc = dynamic_cast<TagLib::Ogg::XiphComment*>(f.tag()))
        return from_flac_pictures(xc->pictureList());
      return std::nullopt;
    }
    if (ext == ".opus") {
      TagLib::Ogg::Opus::File f(p.c_str());
      if (auto* xc = dynamic_cast<TagLib::Ogg::XiphComment*>(f.tag()))
        return from_flac_pictures(xc->pictureList());
      return std::nullopt;
    }
    if (ext == ".wav") {
      TagLib::RIFF::WAV::File f(p.c_str());
      return from_id3v2(dynamic_cast<TagLib::ID3v2::Tag*>(f.tag()));
    }
    if (ext == ".m4a" || ext == ".m4b" || ext == ".mp4") {
      TagLib::MP4::File f(p.c_str());
      const TagLib::MP4::Tag* tag = f.tag();
      if (!tag) return std::nullopt;
      const TagLib::MP4::CoverArtList arts = tag->item("covr").toCoverArtList();
      for (const auto& art : arts)
        if (auto data = from_bytevector(art.data())) return data;
      return std::nullopt;
    }
  } catch (...) {
    return std::nullopt;
  }
  return std::nullopt;
}
