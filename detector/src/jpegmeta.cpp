// MIT licence, SightRadar team.
#include "jpegmeta.hpp"

#include <algorithm>
#include <cstring>

namespace fb {

static bool startsWith(const std::vector<uint8_t>& d, const char* sig, size_t n) {
  return d.size() >= n && std::memcmp(d.data(), sig, n) == 0;
}

bool isJpeg(const std::vector<uint8_t>& b) {
  return b.size() > 4 && b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF;
}

JpegParts splitJpeg(const std::vector<uint8_t>& b) {
  JpegParts p;
  if (!isJpeg(b)) return p;
  size_t i = 2;
  while (i + 4 <= b.size()) {
    if (b[i] != 0xFF) return p;  // corrupt
    // skip fill bytes
    size_t m = i + 1;
    while (m < b.size() && b[m] == 0xFF) m++;
    if (m >= b.size()) return p;
    uint8_t marker = b[m];
    bool metaMarker = (marker >= 0xE0 && marker <= 0xEF) || marker == 0xFE;
    if (!metaMarker) {
      p.restOffset = i;
      p.ok = true;
      return p;
    }
    if (m + 2 >= b.size()) return p;
    size_t len = (size_t(b[m + 1]) << 8) | b[m + 2];
    if (len < 2 || m + 1 + len > b.size()) return p;
    JpegSegment s;
    s.marker = marker;
    s.data.assign(b.begin() + m + 3, b.begin() + m + 1 + len);
    p.header.push_back(std::move(s));
    i = m + 1 + len;
  }
  return p;
}

bool isExif(const JpegSegment& s) { return s.marker == 0xE1 && startsWith(s.data, "Exif\0\0", 6); }
bool isXmp(const JpegSegment& s) {
  return s.marker == 0xE1 && (startsWith(s.data, "http://ns.adobe.com/xap/1.0/\0", 29) ||
                              startsWith(s.data, "http://ns.adobe.com/xmp/extension/\0", 35));
}
bool isIcc(const JpegSegment& s) { return s.marker == 0xE2 && startsWith(s.data, "ICC_PROFILE\0", 12); }
bool isAdobeApp14(const JpegSegment& s) { return s.marker == 0xEE && startsWith(s.data, "Adobe", 5); }
bool isJfif(const JpegSegment& s) { return s.marker == 0xE0 && startsWith(s.data, "JFIF\0", 5); }
static bool isPhotoshop(const JpegSegment& s) {
  return s.marker == 0xED && startsWith(s.data, "Photoshop 3.0\0", 14);
}

std::string extractXmp(const JpegParts& parts) {
  for (const auto& s : parts.header) {
    if (s.marker == 0xE1 && startsWith(s.data, "http://ns.adobe.com/xap/1.0/\0", 29)) {
      return std::string(s.data.begin() + 29, s.data.end());
    }
  }
  return "";
}

// ---- EXIF thumbnail removal ----------------------------------------------
namespace {
struct Tiff {
  std::vector<uint8_t>& d;
  size_t base;  // offset of TIFF header inside d
  bool le;
  bool in(size_t off, size_t n) const { return base + off + n <= d.size(); }
  uint16_t u16(size_t off) const {
    const uint8_t* p = &d[base + off];
    return le ? uint16_t(p[0] | (p[1] << 8)) : uint16_t((p[0] << 8) | p[1]);
  }
  uint32_t u32(size_t off) const {
    const uint8_t* p = &d[base + off];
    return le ? (uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24))
              : ((uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]));
  }
  void w32(size_t off, uint32_t v) {
    uint8_t* p = &d[base + off];
    if (le) { p[0] = v & 0xFF; p[1] = (v >> 8) & 0xFF; p[2] = (v >> 16) & 0xFF; p[3] = (v >> 24) & 0xFF; }
    else { p[3] = v & 0xFF; p[2] = (v >> 8) & 0xFF; p[1] = (v >> 16) & 0xFF; p[0] = (v >> 24) & 0xFF; }
  }
};
}  // namespace

bool removeExifThumbnail(JpegSegment& exif) {
  if (!isExif(exif) || exif.data.size() < 6 + 8) return false;
  auto& d = exif.data;
  Tiff t{d, 6, d[6] == 'I'};
  if (!t.in(4, 4)) return false;
  uint32_t ifd0 = t.u32(4);
  if (!t.in(ifd0, 2)) return false;
  uint16_t n0 = t.u16(ifd0);
  size_t nextPtr = ifd0 + 2 + size_t(n0) * 12;
  if (!t.in(nextPtr, 4)) return false;
  uint32_t ifd1 = t.u32(nextPtr);
  if (ifd1 == 0) return false;
  bool removed = false;
  if (t.in(ifd1, 2)) {
    uint16_t n1 = t.u16(ifd1);
    uint32_t thOff = 0, thLen = 0;
    for (uint16_t k = 0; k < n1; k++) {
      size_t e = ifd1 + 2 + size_t(k) * 12;
      if (!t.in(e, 12)) break;
      uint16_t tag = t.u16(e);
      uint16_t type = t.u16(e + 2);
      uint32_t val = (type == 3) ? t.u16(e + 8) : t.u32(e + 8);
      if (tag == 0x0201) thOff = val;
      if (tag == 0x0202) thLen = val;
      if (tag == 0x0111 || tag == 0x0201) removed = true;  // JPEG or strip thumbnail
    }
    if (thOff && thLen && t.in(thOff, thLen)) {
      std::memset(&d[6 + thOff], 0, thLen);
      removed = true;
    }
  }
  // Unlink IFD1 so readers no longer find a thumbnail.
  t.w32(nextPtr, 0);
  (void)removed;
  return true;  // IFD1 existed and is now unlinked
}

bool removePhotoshopThumbnail(JpegSegment& s) {
  if (!isPhotoshop(s)) return false;
  const auto& d = s.data;
  std::vector<uint8_t> out(d.begin(), d.begin() + 14);
  size_t i = 14;
  bool removed = false;
  while (i + 12 <= d.size() && std::memcmp(&d[i], "8BIM", 4) == 0) {
    size_t start = i;
    uint16_t id = uint16_t((d[i + 4] << 8) | d[i + 5]);
    size_t nameLen = d[i + 6];
    size_t namePad = (nameLen + 1 + 1) & ~size_t(1);  // pascal string padded to even
    size_t sizePos = i + 6 + namePad;
    if (sizePos + 4 > d.size()) break;
    uint32_t sz = (uint32_t(d[sizePos]) << 24) | (uint32_t(d[sizePos + 1]) << 16) |
                  (uint32_t(d[sizePos + 2]) << 8) | uint32_t(d[sizePos + 3]);
    size_t end = sizePos + 4 + sz + (sz & 1);
    if (end > d.size()) break;
    if (id == 0x0409 || id == 0x040C) {
      removed = true;
    } else {
      out.insert(out.end(), d.begin() + start, d.begin() + end);
    }
    i = end;
  }
  if (i < d.size()) out.insert(out.end(), d.begin() + i, d.end());
  if (removed) s.data = std::move(out);
  return removed;
}

static void writeSegment(std::vector<uint8_t>& out, const JpegSegment& s) {
  size_t len = s.data.size() + 2;
  if (len > 0xFFFF) return;  // cannot be represented; drop it
  out.push_back(0xFF);
  out.push_back(s.marker);
  out.push_back(uint8_t(len >> 8));
  out.push_back(uint8_t(len & 0xFF));
  out.insert(out.end(), s.data.begin(), s.data.end());
}

static bool keepInStrip(const JpegSegment& s) { return isIcc(s) || isAdobeApp14(s); }

static bool keepInKeep(const JpegSegment& s) {
  if (isExif(s) || isXmp(s) || isIcc(s) || isAdobeApp14(s) || isJfif(s) || isPhotoshop(s)) return true;
  if (s.marker == 0xFE) return true;  // COM
  return false;  // MPF (gain maps / secondary images), vendor blobs and unknown APPn are dropped
}

static std::vector<JpegSegment> chooseSegments(const JpegParts& src, MetaMode mode, int* thumbs) {
  std::vector<JpegSegment> chosen;
  for (auto s : src.header) {
    if (mode == MetaMode::Strip) {
      if (keepInStrip(s)) chosen.push_back(std::move(s));
      continue;
    }
    if (!keepInKeep(s)) continue;
    if (isExif(s)) {
      // Count only when IFD1 existed.
      std::vector<uint8_t> before = s.data;
      removeExifThumbnail(s);
      if (thumbs && before != s.data) (*thumbs)++;
    }
    if (isPhotoshop(s) && removePhotoshopThumbnail(s) && thumbs) (*thumbs)++;
    chosen.push_back(std::move(s));
  }
  // JFIF (if any) must come first; EXIF next.
  std::stable_partition(chosen.begin(), chosen.end(), [](const JpegSegment& s) { return isJfif(s); });
  return chosen;
}

std::vector<uint8_t> mergeMetadata(const std::vector<uint8_t>& source,
                                   const std::vector<uint8_t>& encoded, MetaMode mode,
                                   int* thumbs) {
  JpegParts src = splitJpeg(source);
  JpegParts enc = splitJpeg(encoded);
  if (!enc.ok) return encoded;
  std::vector<JpegSegment> chosen;
  if (src.ok) chosen = chooseSegments(src, mode, thumbs);
  bool haveJfif = false, haveIcc = false, haveApp14 = false;
  for (auto& s : chosen) {
    haveJfif |= isJfif(s);
    haveIcc |= isIcc(s);
    haveApp14 |= isAdobeApp14(s);
  }
  std::vector<uint8_t> out = {0xFF, 0xD8};
  // A JFIF header from the encoder goes first when the source had none.
  if (!haveJfif) {
    for (auto& s : enc.header)
      if (isJfif(s)) { writeSegment(out, s); break; }
  }
  for (auto& s : chosen) writeSegment(out, s);
  for (auto& s : enc.header) {
    if (isJfif(s)) continue;
    if (isIcc(s) && haveIcc) continue;
    if (isAdobeApp14(s) && haveApp14) continue;
    if (isExif(s) || isXmp(s)) continue;
    writeSegment(out, s);
  }
  out.insert(out.end(), encoded.begin() + enc.restOffset, encoded.end());
  return out;
}

static std::vector<uint8_t> rebuild(const std::vector<uint8_t>& source, const JpegParts& p,
                                    const std::vector<JpegSegment>& segs) {
  std::vector<uint8_t> out = {0xFF, 0xD8};
  for (auto& s : segs) writeSegment(out, s);
  out.insert(out.end(), source.begin() + p.restOffset, source.end());
  return out;
}

std::vector<uint8_t> stripLossless(const std::vector<uint8_t>& source) {
  JpegParts p = splitJpeg(source);
  if (!p.ok) return {};
  return rebuild(source, p, chooseSegments(p, MetaMode::Strip, nullptr));
}

std::vector<uint8_t> removeThumbnailsLossless(const std::vector<uint8_t>& source, int* removed) {
  JpegParts p = splitJpeg(source);
  if (!p.ok) return {};
  return rebuild(source, p, chooseSegments(p, MetaMode::Keep, removed));
}

}  // namespace fb
