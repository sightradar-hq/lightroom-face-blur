// faceblur: finds faces in a photo and blurs, pixelates or covers them.
// Used by the "Face Blur on Export" Lightroom Classic plug-in.
// Everything runs on this computer; nothing is uploaded.
// MIT licence, SightRadar team.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <opencv2/core.hpp>
#include <opencv2/core/utility.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <sstream>
#include <string>
#include <vector>

#include "faces.hpp"
#include "jpegmeta.hpp"
#include "xmpregions.hpp"

#ifdef _WIN32
#define NOMINMAX  // windows.h would redefine std::min and std::max
#include <windows.h>
#endif

#ifndef FACEBLUR_VERSION
#define FACEBLUR_VERSION "0.0.0-dev"
#endif

namespace fs = std::filesystem;
using namespace fb;

namespace {

fs::path toPath(const std::string& utf8) {
#ifdef _WIN32
  int n = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
  std::wstring w(n > 0 ? n - 1 : 0, L'\0');
  if (n > 1) MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, w.data(), n);
  return fs::path(w);
#else
  return fs::path(utf8);
#endif
}

bool readFile(const fs::path& p, std::vector<uint8_t>& out) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return false;
  out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  return true;
}

bool writeFileAtomic(const fs::path& p, const std::vector<uint8_t>& data) {
  fs::path tmp = p;
  tmp += ".faceblur-tmp";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    f.close();  // a full disk often shows only here
    if (!f) {
      std::error_code ignored;
      fs::remove(tmp, ignored);
      return false;
    }
  }
  std::error_code ec;
  fs::rename(tmp, p, ec);
  if (ec) {
    fs::remove(tmp, ec);
    return false;
  }
  return true;
}

std::string lower(std::string s) {
  for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

struct Args {
  std::string cmd, in, out;
  std::string style = "blur";
  float pad = 0;
  int minFace = 16;
  float score = 0.6f;
  int quality = 92;
  std::string metadata = "keep";  // keep | strip
  std::string people = "all";     // all | untagged | tagged
  int detail = 4096;
  int threads = 0;
  long long maxBytes = 0;  // 0 = no limit
  bool json = false;
};

void usage() {
  std::cout <<
      "faceblur " FACEBLUR_VERSION "\n"
      "Finds faces in a photo and blurs, pixelates or covers them. Runs locally.\n\n"
      "Usage:\n"
      "  faceblur detect <image> [options]\n"
      "  faceblur redact <in.jpg> <out.jpg> [options]\n"
      "  faceblur selftest\n"
      "  faceblur --version\n\n"
      "Options:\n"
      "  --style blur|strong|pixelate|box|outline   how to hide a face (default blur: soft, face-shaped;\n"
      "                      strong is smoother and more even; outline only marks)\n"
      "  --pad 0             extra margin around each face, as a share of its size (0.25 also covers the hair)\n"
      "  --min-face 16       ignore faces smaller than this many pixels\n"
      "  --score 0.6         detector confidence, 0.3-0.95 (lower finds more faces)\n"
      "  --detail 4096       long side for the small-face pass; 0 = full resolution\n"
      "  --quality 92        JPEG quality when the photo is re-encoded\n"
      "  --max-bytes N       lower the JPEG quality until the file is at most N bytes\n"
      "  --metadata keep|strip   keep the file's metadata (minus thumbnails) or strip it\n"
      "  --people all|untagged|tagged   use the file's named face regions (XMP):\n"
      "                      untagged = redact only faces without a person name\n"
      "                      tagged   = redact only faces with a person name\n"
      "  --threads N         worker threads (default: all cores)\n"
      "  --json              print JSON instead of key=value lines\n";
}

bool parseArgs(const std::vector<std::string>& a, Args& o, std::string& err) {
  std::vector<std::string> pos;
  for (size_t i = 0; i < a.size(); i++) {
    const std::string& k = a[i];
    auto val = [&](std::string& v) -> bool {
      if (i + 1 >= a.size()) { err = "missing value for " + k; return false; }
      v = a[++i];
      return true;
    };
    std::string v;
    if (k == "--json") o.json = true;
    else if (k == "--style") { if (!val(v)) return false; o.style = lower(v); }
    else if (k == "--pad") { if (!val(v)) return false; o.pad = std::stof(v); }
    else if (k == "--min-face") { if (!val(v)) return false; o.minFace = std::stoi(v); }
    else if (k == "--score") { if (!val(v)) return false; o.score = std::stof(v); }
    else if (k == "--quality") { if (!val(v)) return false; o.quality = std::stoi(v); }
    else if (k == "--metadata") { if (!val(v)) return false; o.metadata = lower(v); }
    else if (k == "--people") { if (!val(v)) return false; o.people = lower(v); }
    else if (k == "--detail") { if (!val(v)) return false; o.detail = std::stoi(v); }
    else if (k == "--threads") { if (!val(v)) return false; o.threads = std::stoi(v); }
    else if (k == "--max-bytes") { if (!val(v)) return false; o.maxBytes = std::stoll(v); }
    else if (k.size() > 1 && k[0] == '-' && k[1] == '-') { err = "unknown option " + k; return false; }
    else pos.push_back(k);
  }
  if (pos.empty()) { err = "no command"; return false; }
  o.cmd = pos[0];
  if (o.cmd == "detect") {
    if (pos.size() != 2) { err = "detect needs one image path"; return false; }
    o.in = pos[1];
  } else if (o.cmd == "redact") {
    if (pos.size() != 3) { err = "redact needs an input and an output path"; return false; }
    o.in = pos[1];
    o.out = pos[2];
  } else if (o.cmd != "selftest") {
    err = "unknown command " + o.cmd;
    return false;
  }
  Style s;
  if (!parseStyle(o.style, s)) { err = "unknown style " + o.style; return false; }
  if (o.metadata != "keep" && o.metadata != "strip") { err = "metadata must be keep or strip"; return false; }
  if (o.people != "all" && o.people != "untagged" && o.people != "tagged") {
    err = "people must be all, untagged or tagged";
    return false;
  }
  if (o.pad < 0 || o.pad > 2) { err = "pad must be between 0 and 2"; return false; }
  if (o.score < 0.05f || o.score > 0.99f) { err = "score must be between 0.05 and 0.99"; return false; }
  if (o.quality < 1 || o.quality > 100) { err = "quality must be 1-100"; return false; }
  if (o.minFace < 1) o.minFace = 1;
  return true;
}

// ---- output ---------------------------------------------------------------
struct Report {
  std::vector<std::pair<std::string, std::string>> kv;
  std::vector<Face> faces;
  void set(const std::string& k, const std::string& v) { kv.emplace_back(k, v); }
  void set(const std::string& k, long long v) { kv.emplace_back(k, std::to_string(v)); }
};

std::string jsonEscape(const std::string& s) {
  std::string o;
  for (char c : s) {
    if (c == '"' || c == '\\') { o += '\\'; o += c; }
    else if (static_cast<unsigned char>(c) < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
    else o += c;
  }
  return o;
}

std::string kvClean(std::string s) {
  for (auto& c : s) if (c == '\n' || c == '\r' || c == ',') c = ' ';
  return s;
}

void print(const Report& r, bool json) {
  if (json) {
    std::ostringstream o;
    o << "{";
    for (auto& p : r.kv) {
      bool num = !p.second.empty() && p.second.find_first_not_of("-0123456789") == std::string::npos;
      o << "\"" << p.first << "\":" << (num ? p.second : "\"" + jsonEscape(p.second) + "\"") << ",";
    }
    o << "\"face_list\":[";
    for (size_t i = 0; i < r.faces.size(); i++) {
      const auto& f = r.faces[i];
      char b[256];
      std::snprintf(b, sizeof b, "{\"x\":%.1f,\"y\":%.1f,\"w\":%.1f,\"h\":%.1f,\"score\":%.3f,", f.box.x, f.box.y,
                    f.box.width, f.box.height, f.score);
      o << (i ? "," : "") << b << "\"tagged\":" << (f.tagged ? "true" : "false")
        << ",\"from_region\":" << (f.fromRegion ? "true" : "false") << ",\"redacted\":" << (f.redact ? "true" : "false")
        << ",\"points\":[";
      for (int k = 0; f.hasPoints && k < 5; k++) {
        std::snprintf(b, sizeof b, "%s[%.2f,%.2f]", k ? "," : "", f.point[k].x, f.point[k].y);
        o << b;
      }
      o << "],\"name\":\"" << jsonEscape(f.name) << "\"}";
    }
    o << "]}";
    std::cout << o.str() << std::endl;
    return;
  }
  for (auto& p : r.kv) std::cout << p.first << "=" << kvClean(p.second) << "\n";
  for (auto& f : r.faces) {
    char b[256];
    std::snprintf(b, sizeof b, "face=%.0f,%.0f,%.0f,%.0f,%.3f,%d,%d,%d,", f.box.x, f.box.y, f.box.width,
                  f.box.height, f.score, f.tagged ? 1 : 0, f.redact ? 1 : 0, f.fromRegion ? 1 : 0);
    std::cout << b << kvClean(f.name) << "\n";
  }
  std::cout.flush();
}

int fail(const std::string& msg, bool json) {
  Report r;
  r.set("ok", 0);
  r.set("error", msg);
  print(r, json);
  return 2;
}

// Matches detector faces with the file's face regions, best overlap first. A
// region names ONE person, so it can match only one face: a neighbour whose box
// also overlaps it must not be taken for the named person.
void applyPeople(std::vector<Face>& faces, const std::vector<Region>& regions, const cv::Size& size,
                 const std::string& people, int* matched) {
  std::vector<bool> used(regions.size(), false);
  struct Pair { float score; size_t face, region; };
  std::vector<Pair> pairs;
  for (size_t fi = 0; fi < faces.size(); fi++) {
    const auto& f = faces[fi];
    for (size_t i = 0; i < regions.size(); i++) {
      const auto& g = regions[i];
      if (!g.type.empty() && g.type != "Face") continue;
      cv::Rect2f rb(float(g.x * size.width), float(g.y * size.height), float(g.w * size.width),
                    float(g.h * size.height));
      float v = iou(f.box, rb);
      cv::Point2f fc(f.box.x + f.box.width / 2, f.box.y + f.box.height / 2);
      cv::Point2f rc(rb.x + rb.width / 2, rb.y + rb.height / 2);
      if (v < 0.2f && !(rb.contains(fc) && f.box.contains(rc))) continue;
      pairs.push_back({v, fi, i});
    }
  }
  std::sort(pairs.begin(), pairs.end(), [](const Pair& x, const Pair& y) { return x.score > y.score; });
  std::vector<bool> taken(faces.size(), false);
  for (const auto& p : pairs) {
    if (taken[p.face] || used[p.region]) continue;
    taken[p.face] = used[p.region] = true;
    if (!regions[p.region].name.empty()) {
      faces[p.face].tagged = true;
      faces[p.face].name = regions[p.region].name;
      (*matched)++;
    }
  }
  // Regions the detector missed: Lightroom (or the photographer) found a face
  // there, so treat it like a detection.
  for (size_t i = 0; i < regions.size(); i++) {
    const auto& g = regions[i];
    if (used[i] || (!g.type.empty() && g.type != "Face")) continue;
    Face f;
    f.box = cv::Rect2f(float(g.x * size.width), float(g.y * size.height), float(g.w * size.width),
                       float(g.h * size.height)) & cv::Rect2f(0, 0, float(size.width), float(size.height));
    if (f.box.area() <= 0) continue;
    f.score = 1.0f;
    f.fromRegion = true;
    f.tagged = !g.name.empty();
    f.name = g.name;
    faces.push_back(f);
  }
  for (auto& f : faces) {
    if (people == "untagged") f.redact = !f.tagged;
    else if (people == "tagged") f.redact = f.tagged;
    else f.redact = true;
  }
}

// The photo the right way up, 8-bit BGR, for the detector.
cv::Mat upright8(const cv::Mat& img, int orientation) {
  cv::Mat m = img;
  if (m.depth() == CV_16U) m.convertTo(m, CV_8U, 1.0 / 257);
  if (m.channels() == 1) cv::cvtColor(m, m, cv::COLOR_GRAY2BGR);
  else if (m.channels() == 4) cv::cvtColor(m, m, cv::COLOR_BGRA2BGR);
  switch (orientation) {
    case 2: cv::flip(m, m, 1); break;
    case 3: cv::rotate(m, m, cv::ROTATE_180); break;
    case 4: cv::flip(m, m, 0); break;
    case 5: cv::transpose(m, m); break;
    case 6: cv::rotate(m, m, cv::ROTATE_90_CLOCKWISE); break;
    case 7: cv::transpose(m, m); cv::rotate(m, m, cv::ROTATE_180); break;
    case 8: cv::rotate(m, m, cv::ROTATE_90_COUNTERCLOCKWISE); break;
    default: break;
  }
  return m;
}

// A box found on the upright photo, in the pixels of the stored photo (W x H).
cv::Rect2f toStored(const cv::Rect2f& b, int orientation, float W, float H) {
  const float x = b.x, y = b.y, w = b.width, h = b.height;
  switch (orientation) {
    case 2: return {W - x - w, y, w, h};
    case 3: return {W - x - w, H - y - h, w, h};
    case 4: return {x, H - y - h, w, h};
    case 5: return {y, x, h, w};
    case 6: return {y, H - x - w, h, w};
    case 7: return {W - y - h, H - x - w, h, w};
    case 8: return {W - y - h, x, h, w};
    default: return b;
  }
}

int selftest(bool json) {
  // Builds a detector and runs it on a blank frame: checks that the embedded
  // model loads on this machine.
  Detector d(0.6f);
  cv::Mat blank(480, 640, CV_8UC3, cv::Scalar(128, 128, 128));
  DetectOptions o;
  auto faces = d.detect(blank, o);
  Report r;
  r.set("ok", faces.empty() ? 1 : 0);
  r.set("version", FACEBLUR_VERSION);
  r.set("faces", (long long)faces.size());
  print(r, json);
  return faces.empty() ? 0 : 3;
}

int run(const Args& a) {
  if (a.threads > 0) cv::setNumThreads(a.threads);
  if (a.cmd == "selftest") return selftest(a.json);
  auto t0 = std::chrono::steady_clock::now();
  std::vector<uint8_t> bytes;
  if (!readFile(toPath(a.in), bytes)) return fail("cannot read " + a.in, a.json);
  const bool jpeg = isJpeg(bytes), png = isPng(bytes);
  // PNG: keep 16-bit colour and transparency. JPEG: keep black-and-white files black-and-white.
  cv::Mat img = cv::imdecode(bytes, png ? int(cv::IMREAD_UNCHANGED)
                                        : int(cv::IMREAD_ANYCOLOR) | int(cv::IMREAD_IGNORE_ORIENTATION));
  if (img.empty()) return fail("cannot decode image " + a.in, a.json);

  std::vector<Region> regions;
  int orientation = 1;
  if (jpeg) {
    JpegParts parts = splitJpeg(bytes);
    if (parts.ok) {
      regions = parseRegions(extractXmp(parts));
      orientation = jpegOrientation(parts);
    }
  } else if (png) {
    regions = parseRegions(extractPngXmp(bytes));
    orientation = pngOrientation(bytes);
  }

  DetectOptions opt;
  opt.score = a.score;
  opt.minFace = a.minFace;
  opt.detail = a.detail;
  Detector det(a.score);
  auto faces = det.detect(upright8(img, orientation), opt);
  for (auto& f : faces) {
    f.box = toStored(f.box, orientation, float(img.cols), float(img.rows));
    for (auto& e : f.point) {
      cv::Rect2f p = toStored(cv::Rect2f(e.x, e.y, 0, 0), orientation, float(img.cols), float(img.rows));
      e = cv::Point2f(p.x, p.y);
    }
  }
  int detected = int(faces.size());
  int matched = 0;
  int namedRegions = 0;
  for (auto& g : regions) if (!g.name.empty()) namedRegions++;
  applyPeople(faces, regions, img.size(), a.people, &matched);
  auto t1 = std::chrono::steady_clock::now();

  Report r;
  r.set("ok", 1);
  r.set("width", img.cols);
  r.set("height", img.rows);
  r.set("faces", (long long)faces.size());
  r.set("detected", detected);
  r.set("regions", (long long)regions.size());
  r.set("named_regions", namedRegions);
  r.set("matched", matched);
  int toRedact = 0;
  for (auto& f : faces) toRedact += f.redact ? 1 : 0;
  r.set("redacted", a.cmd == "redact" ? toRedact : 0);
  r.set("detect_ms", (long long)std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count());

  if (a.cmd == "redact") {
    Style style;
    parseStyle(a.style, style);
    MetaMode mode = a.metadata == "strip" ? MetaMode::Strip : MetaMode::Keep;
    std::vector<uint8_t> out;
    int thumbs = 0;
    std::string action;
    std::string ext = lower(toPath(a.out).extension().string());
    const bool outJpeg = ext == ".jpg" || ext == ".jpeg" || ext == ".jpe" || ext.empty();
    if (!outJpeg && ext != ".png") return fail("only JPEG and PNG files can be written, not " + ext, a.json);
    r.set("style", a.style);
    if (toRedact == 0 && ((jpeg && outJpeg) || (png && !outJpeg))) {
      // Nothing to cover: do not re-encode (no quality loss).
      if (mode == MetaMode::Keep) { out = bytes; action = "unchanged"; }
      else {
        out = jpeg ? stripLossless(bytes) : mergePngMetadata(bytes, bytes, mode, nullptr);
        action = "metadata_stripped";
      }
      if (out.empty()) return fail("cannot parse the file structure", a.json);
    } else {
      std::vector<cv::Mat> before(faces.size());
      for (size_t i = 0; i < faces.size(); i++)
        if (faces[i].redact) before[i] = faceSample(img, faces[i].box);
      for (auto& f : faces)
        if (f.redact) redactFace(img, f, style, a.pad);
      if (style != Style::Outline)
        for (size_t i = 0; i < faces.size(); i++)
          if (faces[i].redact && !isCovered(before[i], faceSample(img, faces[i].box)))
            return fail("a face area did not change, so the photo was not saved", a.json);
      std::vector<uchar> enc;
      if (outJpeg) {
        cv::Mat flat = img;
        if (flat.depth() == CV_16U) flat.convertTo(flat, CV_8U, 1.0 / 257);
        if (flat.channels() == 4) cv::cvtColor(flat, flat, cv::COLOR_BGRA2BGR);
        int quality = a.quality;
        while (true) {
          std::vector<int> params = {cv::IMWRITE_JPEG_QUALITY, quality, cv::IMWRITE_JPEG_OPTIMIZE, 1};
          if (quality >= 90) {
            params.push_back(cv::IMWRITE_JPEG_SAMPLING_FACTOR);
            params.push_back(cv::IMWRITE_JPEG_SAMPLING_FACTOR_444);
          }
          if (!cv::imencode(".jpg", flat, enc, params)) return fail("cannot encode JPEG", a.json);
          thumbs = 0;
          out = jpeg ? mergeMetadata(bytes, enc, mode, &thumbs) : std::vector<uint8_t>(enc.begin(), enc.end());
          if (a.maxBytes <= 0 || (long long)out.size() <= a.maxBytes || quality <= 10) break;
          // Jump close to the goal, then step.
          quality = std::max(10, (long long)out.size() > a.maxBytes * 2 ? quality * 2 / 3 : quality - 5);
        }
        r.set("quality", quality);
        if (a.maxBytes > 0 && (long long)out.size() > a.maxBytes) r.set("over_limit", 1);
        if (!jpeg) r.set("warning", "metadata is only kept when input and output have the same format");
      } else {
        if (!cv::imencode(".png", img, enc)) return fail("cannot encode PNG", a.json);
        out = png ? mergePngMetadata(bytes, enc, mode, &thumbs) : std::vector<uint8_t>(enc.begin(), enc.end());
        if (out.empty()) return fail("cannot parse the PNG structure", a.json);
        if (!png) r.set("warning", "metadata is only kept when input and output have the same format");
      }
      action = toRedact ? "redacted" : "reencoded";
    }
    if (!writeFileAtomic(toPath(a.out), out)) return fail("cannot write " + a.out, a.json);
    r.set("action", action);
    r.set("thumbnails_removed", thumbs);
  }
  auto t2 = std::chrono::steady_clock::now();
  r.set("total_ms", (long long)std::chrono::duration_cast<std::chrono::milliseconds>(t2 - t0).count());
  r.faces = faces;
  print(r, a.json);
  return 0;
}

}  // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
  std::vector<std::string> args;
  for (int i = 1; i < argc; i++) {
    int n = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, s.data(), n, nullptr, nullptr);
    args.push_back(s);
  }
#else
int main(int argc, char** argv) {
  std::vector<std::string> args(argv + 1, argv + argc);
#endif
  if (args.empty() || args[0] == "-h" || args[0] == "--help") { usage(); return args.empty() ? 1 : 0; }
  if (args[0] == "--version") { std::cout << "faceblur " FACEBLUR_VERSION << std::endl; return 0; }
  Args a;
  std::string err;
  bool json = false;
  for (auto& s : args) if (s == "--json") json = true;
  try {
    if (!parseArgs(args, a, err)) return fail(err, json);
    return run(a);
  } catch (const std::exception& e) {
    return fail(std::string("internal error: ") + e.what(), json);
  }
}
