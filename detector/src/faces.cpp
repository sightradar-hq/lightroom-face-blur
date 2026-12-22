// MIT licence, SightRadar team.
#include "faces.hpp"

#include <algorithm>
#include <cmath>
#include <opencv2/imgproc.hpp>
#include <opencv2/objdetect.hpp>

#include "yunet_model.h"  // generated at build time: kYunetModel, kYunetModelSize

namespace fb {

Detector::Detector(float scoreThreshold)
    : model_(kYunetModel, kYunetModel + kYunetModelSize), score_(scoreThreshold) {}

std::vector<Face> Detector::runPass(const cv::Mat& bgr, double scale, int tile, float score) {
  std::vector<Face> out;
  cv::Mat work;
  if (std::abs(scale - 1.0) < 1e-6) work = bgr;
  else cv::resize(bgr, work, cv::Size(), scale, scale, cv::INTER_AREA);

  std::vector<uchar> empty;
  auto det = cv::FaceDetectorYN::create("onnx", model_, empty, cv::Size(320, 320), score, 0.3f, 5000);

  auto runOn = [&](const cv::Mat& img, int ox, int oy) {
    det->setInputSize(img.size());
    cv::Mat res;
    det->detect(img, res);
    for (int i = 0; i < res.rows; i++) {
      Face f;
      float x = res.at<float>(i, 0), y = res.at<float>(i, 1);
      float w = res.at<float>(i, 2), h = res.at<float>(i, 3);
      f.score = res.at<float>(i, 14);
      f.box = cv::Rect2f(float((x + ox) / scale), float((y + oy) / scale), float(w / scale), float(h / scale));
      f.hasPoints = true;
      for (int e = 0; e < 5; e++)
        f.point[e] = cv::Point2f(float((res.at<float>(i, 4 + 2 * e) + ox) / scale),
                                 float((res.at<float>(i, 5 + 2 * e) + oy) / scale));
      out.push_back(f);
    }
  };

  if (tile <= 0 || (work.cols <= tile && work.rows <= tile)) {
    runOn(work, 0, 0);
    return out;
  }
  int overlap = tile / 5;
  int step = tile - overlap;
  for (int y0 = 0;; y0 += step) {
    int y = std::min(y0, std::max(0, work.rows - tile));
    for (int x0 = 0;; x0 += step) {
      int x = std::min(x0, std::max(0, work.cols - tile));
      cv::Rect r(x, y, std::min(tile, work.cols - x), std::min(tile, work.rows - y));
      runOn(work(r), x, y);
      if (x + tile >= work.cols) break;
    }
    if (y + tile >= work.rows) break;
  }
  return out;
}

float iou(const cv::Rect2f& a, const cv::Rect2f& b) {
  float inter = (a & b).area();
  float uni = a.area() + b.area() - inter;
  return uni > 0 ? inter / uni : 0.f;
}

static float containment(const cv::Rect2f& a, const cv::Rect2f& b) {
  float inter = (a & b).area();
  float m = std::min(a.area(), b.area());
  return m > 0 ? inter / m : 0.f;
}

std::vector<Face> mergeFaces(std::vector<Face> faces, float iouThreshold) {
  std::sort(faces.begin(), faces.end(), [](const Face& a, const Face& b) { return a.score > b.score; });
  std::vector<Face> kept;
  for (auto& f : faces) {
    bool merged = false;
    for (auto& k : kept) {
      if (iou(f.box, k.box) > iouThreshold || containment(f.box, k.box) > 0.6f) {
        // Keep the union so a face cut by a tile edge is still fully covered,
        // but only when the two boxes are similar in size, and the other one is
        // about as sure: a weak guess must not pull the cover off the face.
        float ratio = std::min(f.box.area(), k.box.area()) / std::max(f.box.area(), k.box.area());
        if (ratio > 0.25f && f.score > 0.8f * k.score) k.box = k.box | f.box;
        merged = true;
        break;
      }
    }
    if (!merged) kept.push_back(f);
  }
  return kept;
}

std::vector<Face> Detector::detect(const cv::Mat& bgr, const DetectOptions& opt) {
  int longSide = std::max(bgr.cols, bgr.rows);
  std::vector<Face> all;
  // Coarse pass on the whole frame: large and medium faces.
  double coarse = std::min(1.0, 1280.0 / longSide);
  auto a = runPass(bgr, coarse, 0, opt.score);
  all.insert(all.end(), a.begin(), a.end());
  // Fine pass in tiles: small faces in group photos.
  double fine = opt.detail <= 0 ? 1.0 : std::min(1.0, double(opt.detail) / longSide);
  if (fine > coarse * 1.15) {
    auto b = runPass(bgr, fine, opt.tile, opt.score);
    all.insert(all.end(), b.begin(), b.end());
  }
  auto merged = mergeFaces(all, 0.35f);
  std::vector<Face> out;
  cv::Rect2f frame(0, 0, float(bgr.cols), float(bgr.rows));
  for (auto& f : merged) {
    f.box &= frame;
    if (std::min(f.box.width, f.box.height) >= float(opt.minFace)) out.push_back(f);
  }
  std::sort(out.begin(), out.end(), [](const Face& p, const Face& q) {
    return p.box.y != q.box.y ? p.box.y < q.box.y : p.box.x < q.box.x;
  });
  return out;
}

bool parseStyle(const std::string& s, Style& out) {
  if (s == "blur" || s == "soft") out = Style::Soft;
  else if (s == "strong") out = Style::Strong;
  else if (s == "pixelate") out = Style::Pixelate;
  else if (s == "box") out = Style::Box;
  else if (s == "outline") out = Style::Outline;
  else return false;
  return true;
}

namespace {

// ---- the look: every number in one place, from face-kit 0.1.9 ---------------
// Fully covered up to FULL times the face outline, untouched from EDGE on.
constexpr double kFull = 1.1, kEdge = 1.3;
// Extra cover on every side, as a share of the face. On a turned head the ear, beard
// and hairline come into view, and there the eyes are closer together.
constexpr double kMarginFront = 0.05, kMarginTurned = 0.15;
constexpr double kEyesFront = 0.42, kEyesTurned = 0.32;  // distance between the eyes / short side of the box
// blur: standard deviation as a share of the face's short side. even: how far the
// inner blur is mixed towards the average colour of the face (0 = not, 1 = fully).
struct Level { double blur, even; };
constexpr Level kSoft = {0.24, 0.25}, kStrong = {0.30, 0.75};
constexpr double kRimBlur = 1.0;    // share of it at the rim
constexpr double kCells = 32;       // short side of the small working copy
constexpr double kMinBlur = 2.5;    // pixels
constexpr double kBlocks = 3.5;       // pixel blocks across the covered face
constexpr double kMinBlock = 4;     // pixels
constexpr double kBlockEdge = 0.08; // soft edge around the pixel blocks, in face sizes
constexpr double kFaceRatio = 0.76; // width / height of a typical face
constexpr double kPi = 3.14159265358979323846;

double clampd(double v, double lo, double hi) { return std::min(hi, std::max(lo, v)); }
double smooth(double t) { t = clampd(t, 0, 1); return t * t * (3 - 2 * t); }

double turnMargin(const Face& f) {
  if (!f.hasPoints) return kMarginTurned;
  const double gap = std::hypot(f.point[1].x - f.point[0].x, f.point[1].y - f.point[0].y) / std::min(f.box.width, f.box.height);
  if (!std::isfinite(gap)) return kMarginTurned;
  return kMarginFront + (kMarginTurned - kMarginFront) * clampd((kEyesFront - gap) / (kEyesFront - kEyesTurned), 0, 1);
}

struct Oval { double cx, cy, rx, ry, angle; };

// The oval of a face, turned with the head. The tilt comes from the line between
// the eyes together with the line from the eyes to the mouth. The detector's box
// is upright, so for a tilted head it is wider than the face.
Oval faceOval(const Face& f) {
  const double w = f.box.width, h = f.box.height;
  Oval o{f.box.x + w / 2, f.box.y + h / 2, w / 2, h / 2, 0};
  if (!f.hasPoints) return o;
  const auto &re = f.point[0], &le = f.point[1], &rm = f.point[3], &lm = f.point[4];
  const double ex = le.x - re.x, ey = le.y - re.y;
  const double mx = (rm.x + lm.x - re.x - le.x) / 2, my = (rm.y + lm.y - re.y - le.y) / 2;
  const double dx = ex + my, dy = ey - mx;
  if (!std::isfinite(dx) || !std::isfinite(dy) || std::hypot(dx, dy) < 0.15 * std::min(w, h)) return o;
  o.angle = std::atan2(dy, dx);
  const double c2 = std::pow(std::cos(o.angle), 2), s2 = 1 - c2;
  const double q = (w * w) / (h * h), den = c2 - q * s2;
  const double solved = std::abs(den) > 0.05 ? std::sqrt(std::max(0.0, (q * c2 - s2) / den)) : kFaceRatio;
  const double sure = std::pow(std::cos(2 * o.angle), 2);
  const double r = clampd(kFaceRatio + (solved - kFaceRatio) * sure, 0.62, 1.1);
  o.ry = std::sqrt((w * w + h * h) / (4 * (1 + r * r)));
  o.rx = r * o.ry;
  return o;
}

struct Cover {
  Oval o;
  bool square;  // a plain area: covered to its corners
  double cs, sn;
  // 1 on the outline of the face or area, less inside.
  double dist(double x, double y) const {
    const double u = ((x - o.cx) * cs + (y - o.cy) * sn) / o.rx, v = ((y - o.cy) * cs - (x - o.cx) * sn) / o.ry;
    if (!square) return std::hypot(u, v);
    const double p = std::max(std::abs(u) - 1, 0.0), q = std::max(std::abs(v) - 1, 0.0);
    return p > 0 || q > 0 ? 1 + std::hypot(p, q) : std::max(std::abs(u), std::abs(v));
  }
  // Height on the face, turned with it: -1 at the top, 1 at the bottom.
  double down(double x, double y) const { return ((y - o.cy) * cs - (x - o.cx) * sn) / o.ry; }
  cv::Point2d reach(double r) const {
    if (square) return {o.rx * r, o.ry * r};
    return {r * std::hypot(o.rx * cs, o.ry * sn), r * std::hypot(o.rx * sn, o.ry * cs)};
  }
};

// Blurs the colours of a small float picture, each cell counting by its weight.
cv::Mat weightedBlur(const cv::Mat& colour, const cv::Mat& weight, double sigma) {
  sigma = std::max(0.6, sigma);
  const int n = 2 * std::max(1, int(std::ceil(sigma * 3))) + 1;
  const cv::Mat k = cv::getGaussianKernel(n, sigma, CV_32F);
  cv::Mat sum;
  cv::sepFilter2D(weight, sum, CV_32F, k, k, cv::Point(-1, -1), 0, cv::BORDER_CONSTANT);
  sum = cv::max(sum, 1e-6);
  std::vector<cv::Mat> planes;
  cv::split(colour, planes);
  for (auto& p : planes) {
    cv::Mat t = p.mul(weight);
    cv::sepFilter2D(t, t, CV_32F, k, k, cv::Point(-1, -1), 0, cv::BORDER_CONSTANT);
    cv::divide(t, sum, p);
  }
  cv::Mat out;
  cv::merge(planes, out);
  return out;
}

// Splits a float picture into colour (weighted by how opaque it is) and opacity 0..1.
void splitOpacity(const cv::Mat& px, double top, cv::Mat& colour, cv::Mat& opaque) {
  if (px.channels() != 4) {
    colour = px;
    opaque = cv::Mat(px.size(), CV_32F, cv::Scalar(1));
    return;
  }
  std::vector<cv::Mat> c;
  cv::split(px, c);
  opaque = c[3] / top;
  c.pop_back();
  cv::merge(c, colour);
}

// Mixes the inner blur towards one tone: the face's own average colour, a little
// lighter at the top and darker at the bottom and sides. That shading is the same
// for everyone, so the face still looks round, but the light and colour that
// belong to this person are gone.
void evenTone(const cv::Mat& colour, const cv::Mat& skin, const cv::Mat& dist, const cv::Mat& down, double top,
              double even, cv::Mat& blurred) {
  const int cc = colour.channels();
  double mean[3] = {0, 0, 0}, sum = 0;
  for (int y = 0; y < colour.rows; y++)
    for (int x = 0; x < colour.cols; x++) {
      if (dist.at<float>(y, x) > 1) continue;
      const double w = skin.at<float>(y, x);
      sum += w;
      for (int q = 0; q < cc; q++) mean[q] += colour.ptr<float>(y)[x * cc + q] * w;
    }
  if (sum <= 0) return;
  for (int y = 0; y < colour.rows; y++)
    for (int x = 0; x < colour.cols; x++) {
      const double v = clampd(down.at<float>(y, x), -1.4, 1.4), d = std::min(double(dist.at<float>(y, x)), 1.4);
      const double shade = 1.05 - 0.09 * v - 0.09 * d * d;
      float* p = blurred.ptr<float>(y) + x * cc;
      for (int q = 0; q < cc; q++) p[q] += float((std::min(top, mean[q] / sum * shade) - p[q]) * even);
    }
}

void softBlur(cv::Mat& img, const cv::Rect& region, const Cover& c, double shortSide, bool isFace, double full,
              double edge, const Level& level) {
  const double top = img.depth() == CV_16U ? 65535 : 255;
  const double k = std::min(1.0, kCells / shortSide);  // work on a small copy: plenty for a blur this strong
  const cv::Size size(std::max(2, int(std::lround(region.width * k))), std::max(2, int(std::lround(region.height * k))));
  cv::Mat roi = img(region), small, colour, opaque;
  cv::resize(roi, small, size, 0, 0, cv::INTER_AREA);
  small.convertTo(small, CV_32F);
  splitOpacity(small, top, colour, opaque);
  cv::Mat rim(size, CV_32F), see(size, CV_32F), skin(size, CV_32F), dist(size, CV_32F), down(size, CV_32F);
  for (int y = 0; y < size.height; y++)
    for (int x = 0; x < size.width; x++) {
      const double px = region.x + (x + 0.5) / size.width * region.width;
      const double py = region.y + (y + 0.5) / size.height * region.height;
      const double d = c.dist(px, py);
      dist.at<float>(y, x) = float(d);
      down.at<float>(y, x) = float(c.down(px, py));
      const double r = smooth((d - 0.8) / 0.4);
      rim.at<float>(y, x) = float(r);
      see.at<float>(y, x) = float(1 - smooth((d - full) / (edge - full)));
      skin.at<float>(y, x) = float(opaque.at<float>(y, x) * (isFace ? 1 - 0.85 * r : 1));
    }
  const double sigma = std::max(kMinBlur, shortSide * level.blur) * k;
  // The middle takes its colour from the face; towards the rim it eases into the
  // colours that are really there, so no patch of skin colour with an edge shows.
  cv::Mat cover = weightedBlur(colour, skin, sigma);
  if (isFace) {
    evenTone(colour, skin, dist, down, top, level.even, cover);
    cv::Mat light = weightedBlur(colour, opaque, sigma * kRimBlur), r3;
    cv::merge(std::vector<cv::Mat>(cover.channels(), rim), r3);
    cover = cover + (light - cover).mul(r3);
  }
  cv::Mat big, alpha;
  cv::resize(cover, big, region.size(), 0, 0, cv::INTER_CUBIC);
  cv::resize(see, alpha, region.size(), 0, 0, cv::INTER_LINEAR);
  const int n = img.channels(), cc = cover.channels();
  for (int y = 0; y < region.height; y++) {
    const float *b = big.ptr<float>(y), *a = alpha.ptr<float>(y);
    for (int x = 0; x < region.width; x++) {
      if (a[x] <= 0) continue;
      for (int q = 0; q < cc; q++) {
        if (img.depth() == CV_16U) {
          auto& v = roi.ptr<uint16_t>(y)[x * n + q];
          v = cv::saturate_cast<uint16_t>(v + (b[x * cc + q] - v) * a[x]);
        } else {
          auto& v = roi.ptr<uchar>(y)[x * n + q];
          v = cv::saturate_cast<uchar>(v + (b[x * cc + q] - v) * a[x]);
        }
      }
    }
  }
}

// Square blocks, cut to the face with a short soft edge, so none sticks out over
// hair or background.
void pixelate(cv::Mat& img, const cv::Rect& region, const Cover& c, double shortSide, double full, double edge) {
  const double top = img.depth() == CV_16U ? 65535 : 255;
  const int s = std::max(2, int(std::lround(std::max(kMinBlock, shortSide * kEdge / kBlocks))));
  const cv::Point2d cover = c.reach(edge);
  const int nx = 2 * int(std::ceil(cover.x / s)) + 1, ny = 2 * int(std::ceil(cover.y / s)) + 1;
  const int gx = int(std::lround(c.o.cx - nx * s / 2.0)), gy = int(std::lround(c.o.cy - ny * s / 2.0));
  const cv::Rect frame(0, 0, img.cols, img.rows);
  const int cc = img.channels() == 4 ? 3 : img.channels();
  cv::Mat colour(ny, nx, CV_32FC(cc), cv::Scalar::all(0)), weight(ny, nx, CV_32F, cv::Scalar(0));
  for (int j = 0; j < ny; j++)
    for (int i = 0; i < nx; i++) {
      const cv::Rect r = cv::Rect(gx + i * s, gy + j * s, s, s) & frame;
      if (r.empty()) continue;
      cv::Mat block = img(r), px, col, op;
      block.convertTo(px, CV_32F);
      splitOpacity(px, top, col, op);
      const double sum = cv::sum(op)[0];
      cv::Mat o3;
      cv::merge(std::vector<cv::Mat>(cc, op), o3);
      const cv::Scalar m = cv::sum(col.mul(o3));
      for (int q = 0; q < cc; q++) colour.ptr<float>(j)[i * cc + q] = sum > 0 ? float(m[q] / sum) : 0;
      weight.at<float>(j, i) = float(sum / (double(s) * s));
    }
  // Calm the contrast between neighbouring blocks: it alone can give a face away.
  const cv::Mat calm = weightedBlur(colour, weight, 1);
  const int n = img.channels();
  for (int y = region.y; y < region.y + region.height; y++)
    for (int x = region.x; x < region.x + region.width; x++) {
      const double d = c.dist(x + 0.5, y + 0.5);
      if (d >= edge) continue;
      const int j = std::min(ny - 1, std::max(0, (y - gy) / s)), i = std::min(nx - 1, std::max(0, (x - gx) / s));
      if (weight.at<float>(j, i) <= 0) continue;
      const float* v = calm.ptr<float>(j) + i * cc;
      const double a = 1 - smooth((d - full) / (edge - full));
      for (int q = 0; q < cc; q++) {  // transparency stays as it was
        if (img.depth() == CV_16U) {
          auto& p = img.ptr<uint16_t>(y)[x * n + q];
          p = cv::saturate_cast<uint16_t>(p + (v[q] - p) * a);
        } else {
          auto& p = img.ptr<uchar>(y)[x * n + q];
          p = cv::saturate_cast<uchar>(p + (v[q] - p) * a);
        }
      }
    }
}

}  // namespace

void redactFace(cv::Mat& img, const Face& face, Style style, float margin) {
  const double top = img.depth() == CV_16U ? 65535 : 255;  // also "fully opaque" for alpha
  const cv::Rect frame(0, 0, img.cols, img.rows);
  // A named region the detector did not confirm is a plain area: cover it to its corners.
  const bool square = face.fromRegion || style == Style::Box;
  Oval o = square ? Oval{face.box.x + face.box.width / 2.0, face.box.y + face.box.height / 2.0, face.box.width / 2.0,
                         face.box.height / 2.0, 0}
                  : faceOval(face);
  const double shortSide = 2 * (square ? std::max(std::min(o.rx, o.ry), std::max(o.rx, o.ry) / 3) : std::min(o.rx, o.ry));
  const double grow = 1 + 2 * (margin + (square ? 0 : turnMargin(face)));
  o.rx *= grow;
  o.ry *= grow;
  const Cover c{o, square, std::cos(o.angle), std::sin(o.angle)};
  if (style == Style::Outline) {
    const int t = std::max(2, std::max(img.cols, img.rows) / 600);
    const cv::Scalar red(0, 0, top, top);
    if (square)
      cv::rectangle(img, cv::Rect(cv::Point(int(o.cx - o.rx), int(o.cy - o.ry)), cv::Point(int(o.cx + o.rx), int(o.cy + o.ry))), red, t);
    else
      cv::ellipse(img, cv::RotatedRect(cv::Point2f(float(o.cx), float(o.cy)), cv::Size2f(float(2 * o.rx * kFull), float(2 * o.ry * kFull)),
                                       float(o.angle * 180 / kPi)), red, t, cv::LINE_AA);
    return;
  }
  const double full = style == Style::Box ? 1.4 : square ? 1 : kFull;  // the box: 20% of the face on every side
  const double edge = style == Style::Box ? full : style == Style::Pixelate ? full + kBlockEdge : square ? 1.2 : kEdge;
  const cv::Point2d half = c.reach(edge);
  const int x0 = int(std::floor(o.cx - half.x)), y0 = int(std::floor(o.cy - half.y));
  const cv::Rect region = cv::Rect(x0, y0, int(std::ceil(o.cx + half.x)) - x0, int(std::ceil(o.cy + half.y)) - y0) & frame;
  if (region.empty()) return;
  if (style == Style::Box) img(region).setTo(img.channels() == 4 ? cv::Scalar(0, 0, 0, top) : cv::Scalar(0, 0, 0));
  else if (style == Style::Pixelate) pixelate(img, region, c, shortSide, full, edge);
  else softBlur(img, region, c, shortSide, !square, full, edge, style == Style::Strong ? kStrong : kSoft);
}

cv::Mat faceSample(const cv::Mat& img, const cv::Rect2f& box) {
  const cv::Rect r = cv::Rect(box) & cv::Rect(0, 0, img.cols, img.rows);
  if (r.width < 2 || r.height < 2) return {};
  cv::Mat m;
  cv::resize(img(r), m, cv::Size(std::min(32, r.width), std::min(32, r.height)), 0, 0, cv::INTER_AREA);
  if (m.depth() == CV_16U) m.convertTo(m, CV_32F, 1.0 / 257);
  else m.convertTo(m, CV_32F);
  if (m.channels() == 4) cv::cvtColor(m, m, cv::COLOR_BGRA2GRAY);
  else if (m.channels() == 3) cv::cvtColor(m, m, cv::COLOR_BGR2GRAY);
  return m;
}

bool isCovered(const cv::Mat& before, const cv::Mat& after) {
  if (before.empty()) return true;
  if (before.size() != after.size()) return false;
  const cv::Mat steps = cv::abs(before.colRange(1, before.cols) - before.colRange(0, before.cols - 1));
  const double detail = cv::mean(steps)[0], change = cv::mean(cv::abs(after - before))[0];
  return detail < 1 || change >= 0.15 * detail;  // a flat area has nothing to hide
}

}  // namespace fb
