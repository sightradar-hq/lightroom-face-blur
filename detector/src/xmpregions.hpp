// Reads face regions (Metadata Working Group "mwg-rs" schema) from an XMP
// packet. Lightroom Classic writes these for named people when the export's
// metadata settings include person info. MIT licence, SightRadar team.
#pragma once
#include <string>
#include <vector>

namespace fb {

struct Region {
  std::string name;  // empty when the region has no person name
  std::string type;  // "Face", "Pet", ...
  // Normalised box, top-left origin (converted from MWG centre coordinates).
  double x = 0, y = 0, w = 0, h = 0;
};

std::vector<Region> parseRegions(const std::string& xmp);

}  // namespace fb
