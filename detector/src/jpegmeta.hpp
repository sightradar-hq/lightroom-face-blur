// JPEG and PNG metadata helpers: read, keep or strip metadata without touching
// the compressed image data. MIT licence, SightRadar team.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace fb {

struct JpegSegment {
  uint8_t marker = 0;           // e.g. 0xE1 for APP1
  std::vector<uint8_t> data;    // payload without the 2-byte length
};

struct JpegParts {
  bool ok = false;
  std::vector<JpegSegment> header;  // segments between SOI and the first non-APP/COM marker
  size_t restOffset = 0;            // offset of the first non-APP/COM marker
};

bool isJpeg(const std::vector<uint8_t>& bytes);
JpegParts splitJpeg(const std::vector<uint8_t>& bytes);

// Segment kinds we care about.
bool isExif(const JpegSegment& s);
bool isXmp(const JpegSegment& s);         // standard or extended XMP
bool isIcc(const JpegSegment& s);
bool isAdobeApp14(const JpegSegment& s);
bool isJfif(const JpegSegment& s);

// Returns the XMP packet text (standard packet only), or "".
std::string extractXmp(const JpegParts& parts);

// Removes the EXIF IFD1 thumbnail (it would show the un-redacted photo).
// Returns true when a thumbnail was found and removed.
bool removeExifThumbnail(JpegSegment& exif);

// Removes Photoshop thumbnail resources (0x0409, 0x040C) from an APP13 segment.
bool removePhotoshopThumbnail(JpegSegment& app13);

// EXIF orientation (1 to 8; 1 when there is none).
int exifOrientation(const uint8_t* tiff, size_t n);
int jpegOrientation(const JpegParts& parts);

// Cuts small copies of the photo out of an XMP packet.
bool removeXmpThumbnails(std::string& xmp);

// Removes the camera maker's private block (MakerNote): many cameras keep a
// small copy of the photo in it. Returns true when there was one.
bool removeMakerNote(JpegSegment& exif);

enum class MetaMode { Keep, Strip };

// Builds a new JPEG: SOI + metadata segments chosen from `source` + the
// encoder's own non-metadata segments and image data from `encoded`.
// Keep: copy EXIF (thumbnail removed), XMP, ICC, IPTC/APP13 (thumbnail removed), COM, JFIF.
// Strip: copy only the ICC colour profile (and the orientation, when the photo is stored sideways).
std::vector<uint8_t> mergeMetadata(const std::vector<uint8_t>& source,
                                   const std::vector<uint8_t>& encoded,
                                   MetaMode mode, int* thumbnailsRemoved);

// Lossless strip: same compressed data, only ICC + APP14 kept.
std::vector<uint8_t> stripLossless(const std::vector<uint8_t>& source);

// Lossless keep: same file but with embedded thumbnails removed.
std::vector<uint8_t> removeThumbnailsLossless(const std::vector<uint8_t>& source, int* removed);

bool isPng(const std::vector<uint8_t>& bytes);
std::string extractPngXmp(const std::vector<uint8_t>& png);
int pngOrientation(const std::vector<uint8_t>& png);

// The PNG counterpart of mergeMetadata: colour profile always, EXIF, XMP, text
// and resolution in Keep mode. Returns {} when either file cannot be parsed.
std::vector<uint8_t> mergePngMetadata(const std::vector<uint8_t>& source, const std::vector<uint8_t>& encoded,
                                      MetaMode mode, int* thumbnailsRemoved);

}  // namespace fb
