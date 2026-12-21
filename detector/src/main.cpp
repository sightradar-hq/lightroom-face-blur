// faceblur: finds faces in a photo and blurs, pixelates or covers them.
// Used by the "Face Blur on Export" Lightroom Classic plug-in.
// Everything runs on this computer; nothing is uploaded.
// MIT licence, SightRadar team.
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
#include <sstream>
#include <string>
#include <vector>

#include "faces.hpp"
#include "jpegmeta.hpp"
#include "xmpregions.hpp"

#ifdef _WIN32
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
    if (!f) return false;
  }
  std::error_code ec;
  fs::rename(tmp, p, ec);
  if (ec) {
    fs::remove(p, ec);
    fs::rename(tmp, p, ec);
  }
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
  std::string style = "pixelate";
  float pad = 0.25f;
  int minFace = 16;
  float score = 0.6f;
  int quality = 92;
  std::string metadata = "keep";  // keep | strip
  std::string people = "all";     // all | untagged | tagged
  int detail = 4096;
  int threads = 0;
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
      "  --style blur|pixelate|box|outline   redaction style (default pixelate; outline only marks)\n"
      "  --pad 0.25          extra margin around each face, as a fraction of its size\n"
      "  --min-face 16       ignore faces smaller than this many pixels\n"
      "  --score 0.6         detector confidence, 0.3-0.95 (lower finds more faces)\n"
      "  --detail 4096       long side for the small-face pass; 0 = full resolution\n"
      "  --quality 92        JPEG quality when the photo is re-encoded\n"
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
        << ",\"name\":\"" << jsonEscape(f.name) << "\"}";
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

// Matches detector faces with the file's face regions.
void applyPeople(std::vector<Face>& faces, const std::vector<Region>& regions, const cv::Size& size,
                 const std::string& people, int* matched) {
  std::vector<bool> used(regions.size(), false);
  for (auto& f : faces) {
    float best = 0;
    int bi = -1;
    for (size_t i = 0; i < regions.size(); i++) {
      const auto& g = regions[i];
      if (!g.type.empty() && g.type != "Face") continue;
      cv::Rect2f rb(float(g.x * size.width), float(g.y * size.height), float(g.w * size.width),
                    float(g.h * size.height));
      float v = iou(f.box, rb);
      cv::Point2f fc(f.box.x + f.box.width / 2, f.box.y + f.box.height / 2);
      cv::Point2f rc(rb.x + rb.width / 2, rb.y + rb.height / 2);
      if (v < 0.2f && !(rb.contains(fc) && f.box.contains(rc))) continue;
      if (v + 0.01f > best) { best = v + 0.01f; bi = int(i); }
    }
    if (bi >= 0) {
      used[bi] = true;
      if (!regions[bi].name.empty()) {
        f.tagged = true;
        f.name = regions[bi].name;
        (*matched)++;
      }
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
  bool jpeg = isJpeg(bytes);
  cv::Mat img = cv::imdecode(bytes, cv::IMREAD_COLOR | cv::IMREAD_IGNORE_ORIENTATION);
  if (img.empty()) return fail("cannot decode image " + a.in, a.json);

  std::vector<Region> regions;
  if (jpeg) {
    JpegParts parts = splitJpeg(bytes);
    if (parts.ok) regions = parseRegions(extractXmp(parts));
  }

  DetectOptions opt;
  opt.score = a.score;
  opt.minFace = a.minFace;
  opt.detail = a.detail;
  Detector det(a.score);
  auto faces = det.detect(img, opt);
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
    bool outJpeg = ext == ".jpg" || ext == ".jpeg" || ext == ".jpe" || ext.empty();
    if (toRedact == 0 && jpeg && outJpeg) {
      // Nothing to cover: do not re-encode (no quality loss).
      if (mode == MetaMode::Strip) { out = stripLossless(bytes); action = "metadata_stripped"; }
      else { out = bytes; action = "unchanged"; }
      if (out.empty()) return fail("cannot parse JPEG structure", a.json);
    } else {
      for (auto& f : faces)
        if (f.redact) redactFace(img, f.box, style, a.pad);
      std::vector<uchar> enc;
      if (outJpeg) {
        std::vector<int> params = {cv::IMWRITE_JPEG_QUALITY, a.quality, cv::IMWRITE_JPEG_OPTIMIZE, 1};
        if (a.quality >= 90) {
          params.push_back(cv::IMWRITE_JPEG_SAMPLING_FACTOR);
          params.push_back(cv::IMWRITE_JPEG_SAMPLING_FACTOR_444);
        }
        if (!cv::imencode(".jpg", img, enc, params)) return fail("cannot encode JPEG", a.json);
        out = jpeg ? mergeMetadata(bytes, enc, mode, &thumbs) : std::vector<uint8_t>(enc.begin(), enc.end());
        if (!jpeg && mode == MetaMode::Keep) r.set("warning", "metadata is only kept for JPEG input");
      } else {
        if (!cv::imencode(ext, img, enc)) return fail("cannot encode " + ext, a.json);
        out.assign(enc.begin(), enc.end());
        if (mode == MetaMode::Keep) r.set("warning", "metadata is only kept for JPEG output");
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
