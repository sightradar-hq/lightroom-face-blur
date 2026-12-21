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
        // but only when the two boxes are similar in size.
        float ratio = std::min(f.box.area(), k.box.area()) / std::max(f.box.area(), k.box.area());
        if (ratio > 0.25f) k.box = k.box | f.box;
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
  if (s == "blur") out = Style::Blur;
  else if (s == "pixelate") out = Style::Pixelate;
  else if (s == "box") out = Style::Box;
  else if (s == "outline") out = Style::Outline;
  else return false;
  return true;
}

cv::Rect padBox(const cv::Rect2f& b, float pad, const cv::Size& size) {
  float px = b.width * pad, py = b.height * pad;
  int x0 = std::max(0, int(std::floor(b.x - px)));
  int y0 = std::max(0, int(std::floor(b.y - py)));
  int x1 = std::min(size.width, int(std::ceil(b.x + b.width + px)));
  int y1 = std::min(size.height, int(std::ceil(b.y + b.height + py)));
  return cv::Rect(x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0));
}

void redactFace(cv::Mat& img, const cv::Rect2f& box, Style style, float pad) {
  cv::Rect r = padBox(box, pad, img.size());
  if (r.width < 2 || r.height < 2) return;
  cv::Mat roi = img(r);
  float faceSide = std::max(box.width, box.height);
  if (style == Style::Outline) {
    int t = std::max(2, std::max(img.cols, img.rows) / 600);
    cv::rectangle(img, r, cv::Scalar(0, 0, 255), t);
    return;
  }
  if (style == Style::Box) {
    roi.setTo(cv::Scalar(0, 0, 0));
    return;
  }
  // Mosaic: about 8 blocks across the face (block >= face width / 8).
  int block = std::max(2, int(std::ceil(faceSide / 8.0f)));
  int bw = std::max(1, (r.width + block - 1) / block);
  int bh = std::max(1, (r.height + block - 1) / block);
  cv::Mat small;
  cv::resize(roi, small, cv::Size(bw, bh), 0, 0, cv::INTER_AREA);
  cv::Mat filled;
  if (style == Style::Pixelate) {
    cv::resize(small, filled, roi.size(), 0, 0, cv::INTER_NEAREST);
    filled.copyTo(roi);
    return;
  }
  // Blur: mosaic first (so the detail is really gone), then smooth it.
  // Smooth at 4 px per block (cheap), then scale up.
  cv::Mat mid;
  cv::resize(small, mid, cv::Size(bw * 4, bh * 4), 0, 0, cv::INTER_LINEAR);
  cv::GaussianBlur(mid, mid, cv::Size(0, 0), 3.0);
  cv::resize(mid, filled, roi.size(), 0, 0, cv::INTER_LINEAR);
  // An ellipse inscribed in the padded box still covers the face box's
  // corners when pad >= 0.21; with less padding use the full rectangle.
  if (pad >= 0.21f) {
    cv::Mat mask(roi.size(), CV_8U, cv::Scalar(0));
    // Use the unclamped padded box so faces at the frame edge stay covered.
    cv::Point centre(int(std::lround(box.x + box.width / 2 - r.x)), int(std::lround(box.y + box.height / 2 - r.y)));
    cv::Size axes(int(std::ceil(box.width * (0.5f + pad))), int(std::ceil(box.height * (0.5f + pad))));
    cv::ellipse(mask, centre, axes, 0, 0, 360, cv::Scalar(255), cv::FILLED);
    filled.copyTo(roi, mask);
  } else {
    filled.copyTo(roi);
  }
}

}  // namespace fb
