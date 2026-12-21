// MIT licence, SightRadar team.
#include "xmpregions.hpp"

#include <cstdlib>

namespace fb {

namespace {

std::string decodeEntities(const std::string& s) {
  std::string out;
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] == '&') {
      size_t semi = s.find(';', i);
      if (semi != std::string::npos && semi - i <= 8) {
        std::string ent = s.substr(i + 1, semi - i - 1);
        if (ent == "amp") { out += '&'; i = semi; continue; }
        if (ent == "lt") { out += '<'; i = semi; continue; }
        if (ent == "gt") { out += '>'; i = semi; continue; }
        if (ent == "quot") { out += '"'; i = semi; continue; }
        if (ent == "apos") { out += '\''; i = semi; continue; }
      }
    }
    out += s[i];
  }
  return out;
}

// Finds `prop` either as an attribute (prop="v" / prop='v') or as an element
// (<prop>v</prop>) inside `block`.
bool findProp(const std::string& block, const std::string& prop, std::string& value) {
  size_t pos = 0;
  while ((pos = block.find(prop, pos)) != std::string::npos) {
    size_t after = pos + prop.size();
    char before = pos > 0 ? block[pos - 1] : ' ';
    bool boundary = before == ' ' || before == '\t' || before == '\n' || before == '\r' || before == '<';
    if (!boundary) { pos = after; continue; }
    if (before == '<') {
      if (after < block.size() && block[after] == '>') {
        size_t end = block.find('<', after + 1);
        if (end == std::string::npos) return false;
        value = decodeEntities(block.substr(after + 1, end - after - 1));
        return true;
      }
    } else {
      size_t q = after;
      while (q < block.size() && (block[q] == ' ' || block[q] == '=')) q++;
      if (q < block.size() && (block[q] == '"' || block[q] == '\'')) {
        char quote = block[q];
        size_t end = block.find(quote, q + 1);
        if (end == std::string::npos) return false;
        value = decodeEntities(block.substr(q + 1, end - q - 1));
        return true;
      }
    }
    pos = after;
  }
  return false;
}

double toD(const std::string& s) { return std::strtod(s.c_str(), nullptr); }

}  // namespace

std::vector<Region> parseRegions(const std::string& xmp) {
  std::vector<Region> out;
  size_t list = xmp.find("mwg-rs:RegionList");
  if (list == std::string::npos) return out;
  size_t listEnd = xmp.find("</mwg-rs:RegionList>", list);
  if (listEnd == std::string::npos) listEnd = xmp.size();
  size_t pos = list;
  while (true) {
    size_t li = xmp.find("<rdf:li", pos);
    if (li == std::string::npos || li >= listEnd) break;
    size_t liEnd = xmp.find("</rdf:li>", li);
    size_t selfClose = xmp.find("/>", li);
    size_t tagClose = xmp.find('>', li);
    if (liEnd == std::string::npos || liEnd > listEnd) {
      if (selfClose != std::string::npos && selfClose < listEnd && selfClose < tagClose + 1) liEnd = selfClose;
      else break;
    }
    std::string block = xmp.substr(li, liEnd - li);
    pos = liEnd + 1;
    Region r;
    std::string v;
    if (findProp(block, "mwg-rs:Name", v)) r.name = v;
    if (findProp(block, "mwg-rs:Type", v)) r.type = v;
    std::string unit = "normalized";
    if (findProp(block, "stArea:unit", v)) unit = v;
    std::string sx, sy, sw, sh;
    if (!findProp(block, "stArea:x", sx) || !findProp(block, "stArea:y", sy) ||
        !findProp(block, "stArea:w", sw) || !findProp(block, "stArea:h", sh))
      continue;
    if (unit != "normalized") continue;
    double cx = toD(sx), cy = toD(sy);
    r.w = toD(sw);
    r.h = toD(sh);
    if (r.w <= 0 || r.h <= 0) continue;
    r.x = cx - r.w / 2;
    r.y = cy - r.h / 2;
    out.push_back(r);
  }
  return out;
}

}  // namespace fb
