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

bool removeMakerNote(JpegSegment& exif) {
  if (!isExif(exif) || exif.data.size() < 6 + 14) return false;
  auto& d = exif.data;
  Tiff t{d, 6, d[6] == 'I'};
  const uint32_t ifd0 = t.u32(4);
  if (!t.in(ifd0, 2)) return false;
  size_t sub = 0;
  for (uint16_t k = 0, n = t.u16(ifd0); k < n; k++) {
    const size_t e = size_t(ifd0) + 2 + size_t(k) * 12;
    if (!t.in(e, 12)) return false;
    if (t.u16(e) == 0x8769) sub = t.u32(e + 8);
  }
  if (!sub || !t.in(sub, 2)) return false;
  const uint16_t n = t.u16(sub);
  const size_t end = sub + 2 + size_t(n) * 12 + 4;  // entries, then the pointer to the next block
  if (!t.in(sub, end - sub)) return false;
  for (uint16_t k = 0; k < n; k++) {
    const size_t e = sub + 2 + size_t(k) * 12;
    if (t.u16(e) != 0x927C) continue;
    const uint32_t len = t.u32(e + 4), off = t.u32(e + 8);
    if (len > 4 && t.in(off, len)) std::memset(&d[6 + off], 0, len);
    std::memmove(&d[6 + e], &d[6 + e + 12], end - e - 12);
    std::memset(&d[6 + end - 12], 0, 12);
    const uint16_t left = uint16_t(n - 1);
    d[6 + sub] = uint8_t(t.le ? left & 0xFF : left >> 8);
    d[6 + sub + 1] = uint8_t(t.le ? left >> 8 : left & 0xFF);
    return true;
  }
  return false;
}

// Start of a JPEG picture anywhere in the block.
static bool holdsJpeg(const std::vector<uint8_t>& d) {
  static const uint8_t sig[3] = {0xFF, 0xD8, 0xFF};
  return std::search(d.begin(), d.end(), sig, sig + 3) != d.end();
}

// Takes every copy of the photo out of an EXIF block. False: keep nothing of it.
static bool cleanExif(JpegSegment& exif, int* removed) {
  if (removeExifThumbnail(exif) && removed) (*removed)++;
  if (removeMakerNote(exif) && removed) (*removed)++;
  return !holdsJpeg(exif.data);
}

int exifOrientation(const uint8_t* tiff, size_t n) {
  if (n < 14) return 1;
  std::vector<uint8_t> d(tiff, tiff + n);
  if (!((d[0] == 'I' && d[1] == 'I') || (d[0] == 'M' && d[1] == 'M'))) return 1;
  Tiff t{d, 0, d[0] == 'I'};
  uint32_t ifd0 = t.u32(4);
  if (!t.in(ifd0, 2)) return 1;
  uint16_t count = t.u16(ifd0);
  for (uint16_t k = 0; k < count; k++) {
    size_t e = size_t(ifd0) + 2 + size_t(k) * 12;
    if (!t.in(e, 12)) return 1;
    if (t.u16(e) == 0x0112) {
      int v = t.u16(e + 8);
      return v >= 1 && v <= 8 ? v : 1;
    }
  }
  return 1;
}

int jpegOrientation(const JpegParts& p) {
  for (auto& s : p.header)
    if (isExif(s) && s.data.size() > 6) return exifOrientation(s.data.data() + 6, s.data.size() - 6);
  return 1;
}

// XMP can hold small copies of the photo (xmp:Thumbnails), which would show the
// faces. Cuts the element out; returns true when something was removed.
bool removeXmpThumbnails(std::string& xmp) {
  bool removed = false;
  for (const char* tag : {"xmp:Thumbnails", "xap:Thumbnails"}) {
    const std::string open = std::string("<") + tag, close = std::string("</") + tag + ">";
    size_t a;
    while ((a = xmp.find(open)) != std::string::npos) {
      size_t gt = xmp.find('>', a);
      size_t b = xmp.find(close, a);
      if (gt != std::string::npos && xmp[gt - 1] == '/' && (b == std::string::npos || gt < b)) xmp.erase(a, gt + 1 - a);
      else if (b != std::string::npos) xmp.erase(a, b + close.size() - a);
      else xmp.erase(a);
      removed = true;
    }
  }
  return removed;
}

// True for XMP that still carries picture data after removeXmpThumbnails.
static bool holdsPicture(const std::string& xmp) {
  return xmp.find("GImage:Data") != std::string::npos || xmp.find("xmpGImg:image") != std::string::npos ||
         xmp.find("xapGImg:image") != std::string::npos || xmp.find("Thumbnails") != std::string::npos;
}

static bool isExtendedXmp(const JpegSegment& s) {
  return s.marker == 0xE1 && startsWith(s.data, "http://ns.adobe.com/xmp/extension/\0", 35);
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
  bool lostExif = false;
  // Extended XMP comes in parts; look at them together.
  std::string extended;
  for (auto& s : src.header)
    if (isExtendedXmp(s) && s.data.size() > 75) extended.append(s.data.begin() + 75, s.data.end());
  const bool dropExtended = holdsPicture(extended);
  if (dropExtended && mode == MetaMode::Keep && thumbs) (*thumbs)++;
  for (auto s : src.header) {
    if (mode == MetaMode::Strip) {
      if (keepInStrip(s)) chosen.push_back(std::move(s));
      continue;
    }
    if (!keepInKeep(s)) continue;
    if (isExif(s)) {
      if (!cleanExif(s, thumbs)) {
        if (thumbs) (*thumbs)++;
        lostExif = true;
        continue;
      }
    }
    if (isPhotoshop(s) && removePhotoshopThumbnail(s) && thumbs) (*thumbs)++;
    if (isExtendedXmp(s)) {
      if (dropExtended) continue;
    } else if (isXmp(s)) {
      std::string xmp(s.data.begin() + 29, s.data.end());
      if (removeXmpThumbnails(xmp)) {
        s.data.resize(29);
        s.data.insert(s.data.end(), xmp.begin(), xmp.end());
        if (thumbs) (*thumbs)++;
      }
      if (holdsPicture(xmp)) continue;
    }
    chosen.push_back(std::move(s));
  }
  const int orientation = jpegOrientation(src);
  if ((mode == MetaMode::Strip || lostExif) && orientation != 1) {
    // Without this tag a photo stored sideways would show sideways.
    JpegSegment s;
    s.marker = 0xE1;
    s.data = {'E', 'x', 'i', 'f', 0, 0, 'M', 'M', 0, 42, 0, 0, 0, 8, 0, 1, 0x01, 0x12, 0, 3, 0, 0, 0, 1,
              0, uint8_t(orientation), 0, 0, 0, 0, 0, 0};
    chosen.insert(chosen.begin(), std::move(s));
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
  // The Adobe marker describes how the old image data was coded; the new data has its own.
  chosen.erase(std::remove_if(chosen.begin(), chosen.end(), isAdobeApp14), chosen.end());
  bool haveJfif = false, haveIcc = false;
  for (auto& s : chosen) {
    haveJfif |= isJfif(s);
    haveIcc |= isIcc(s);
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

// ---- PNG ------------------------------------------------------------------
namespace {
const uint8_t kPngSig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};

uint32_t be32(const uint8_t* p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}
void put32(std::vector<uint8_t>& o, uint32_t v) {
  for (int s = 24; s >= 0; s -= 8) o.push_back(uint8_t(v >> s));
}
uint32_t crc32(const uint8_t* p, size_t n) {
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) {
    c ^= p[i];
    for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
  }
  return ~c;
}
struct PngChunk {
  std::string type;
  std::vector<uint8_t> data;
};
bool splitPng(const std::vector<uint8_t>& b, std::vector<PngChunk>& out) {
  if (!isPng(b)) return false;
  size_t i = 8;
  while (i + 12 <= b.size()) {
    size_t n = be32(&b[i]);
    if (n > b.size() - i - 12) return false;
    PngChunk c;
    c.type.assign(b.begin() + i + 4, b.begin() + i + 8);
    c.data.assign(b.begin() + i + 8, b.begin() + i + 8 + n);
    i += 12 + n;
    bool end = c.type == "IEND";
    out.push_back(std::move(c));
    if (end) return true;
  }
  return false;
}
void writePng(std::vector<uint8_t>& o, const PngChunk& c) {
  put32(o, uint32_t(c.data.size()));
  size_t from = o.size();
  o.insert(o.end(), c.type.begin(), c.type.end());
  o.insert(o.end(), c.data.begin(), c.data.end());
  put32(o, crc32(&o[from], o.size() - from));
}
const char kXmpKey[] = "XML:com.adobe.xmp";
bool isXmpChunk(const PngChunk& c) {
  return c.type == "iTXt" && c.data.size() > sizeof(kXmpKey) + 4 &&
         std::memcmp(c.data.data(), kXmpKey, sizeof(kXmpKey)) == 0;
}
// Start of the text of an uncompressed XMP chunk, or 0.
size_t xmpTextAt(const PngChunk& c) {
  size_t i = sizeof(kXmpKey);
  if (c.data[i] != 0) return 0;  // compressed
  i += 2;
  for (int z = 0; z < 2; z++) {
    while (i < c.data.size() && c.data[i]) i++;
    i++;
  }
  return i <= c.data.size() ? i : 0;
}
bool isColour(const std::string& t) {
  return t == "iCCP" || t == "sRGB" || t == "gAMA" || t == "cHRM" || t == "cICP";
}
}  // namespace

bool isPng(const std::vector<uint8_t>& b) { return b.size() > 20 && std::memcmp(b.data(), kPngSig, 8) == 0; }

std::string extractPngXmp(const std::vector<uint8_t>& png) {
  std::vector<PngChunk> chunks;
  splitPng(png, chunks);
  for (auto& c : chunks) {
    if (!isXmpChunk(c)) continue;
    size_t at = xmpTextAt(c);
    if (at) return std::string(c.data.begin() + at, c.data.end());
  }
  return "";
}

int pngOrientation(const std::vector<uint8_t>& png) {
  std::vector<PngChunk> chunks;
  splitPng(png, chunks);
  for (auto& c : chunks)
    if (c.type == "eXIf") return exifOrientation(c.data.data(), c.data.size());
  return 1;
}

std::vector<uint8_t> mergePngMetadata(const std::vector<uint8_t>& source, const std::vector<uint8_t>& encoded,
                                      MetaMode mode, int* thumbs) {
  std::vector<PngChunk> src, enc;
  if (!splitPng(source, src) || !splitPng(encoded, enc)) return {};
  std::vector<PngChunk> extra;
  for (auto c : src) {
    const bool text = c.type == "tEXt" || c.type == "zTXt" || c.type == "iTXt";
    if (isColour(c.type)) { extra.push_back(std::move(c)); continue; }
    if (mode == MetaMode::Strip) continue;
    if (c.type == "pHYs" || c.type == "tIME") { extra.push_back(std::move(c)); continue; }
    if (c.type == "eXIf") {
      JpegSegment s;
      s.marker = 0xE1;
      s.data = {'E', 'x', 'i', 'f', 0, 0};
      s.data.insert(s.data.end(), c.data.begin(), c.data.end());
      if (!cleanExif(s, thumbs)) continue;
      c.data.assign(s.data.begin() + 6, s.data.end());
      extra.push_back(std::move(c));
    } else if (isXmpChunk(c)) {
      size_t at = xmpTextAt(c);
      if (!at) continue;  // compressed: cannot be checked for pictures
      std::string xmp(c.data.begin() + at, c.data.end());
      if (removeXmpThumbnails(xmp) && thumbs) (*thumbs)++;
      if (holdsPicture(xmp)) continue;
      c.data.resize(at);
      c.data.insert(c.data.end(), xmp.begin(), xmp.end());
      extra.push_back(std::move(c));
    } else if (text) {
      // "Raw profile type exif" and friends are hex dumps that can hold a thumbnail.
      static const char raw[] = "Raw profile type";
      if (c.data.size() > sizeof(raw) && std::memcmp(c.data.data(), raw, sizeof(raw) - 1) == 0) continue;
      extra.push_back(std::move(c));
    }
  }
  std::vector<uint8_t> out(kPngSig, kPngSig + 8);
  for (auto& c : enc) {
    if (isColour(c.type) || c.type == "pHYs" || c.type == "tIME" || c.type == "eXIf" || c.type == "tEXt" ||
        c.type == "zTXt" || c.type == "iTXt")
      continue;
    writePng(out, c);
    if (c.type == "IHDR")
      for (auto& e : extra) writePng(out, e);
  }
  return out;
}

std::vector<uint8_t> removeThumbnailsLossless(const std::vector<uint8_t>& source, int* removed) {
  JpegParts p = splitJpeg(source);
  if (!p.ok) return {};
  return rebuild(source, p, chooseSegments(p, MetaMode::Keep, removed));
}

}  // namespace fb
