// Face detection (YuNet, multi-scale and tiled) and redaction drawing.
// MIT licence, SightRadar team.
#pragma once
#include <opencv2/core.hpp>
#include <string>
#include <vector>

namespace fb {

struct Face {
  cv::Rect2f box;  // in original image pixels
  float score = 0;
  bool tagged = false;     // matched a named face region from the file's XMP
  bool fromRegion = false; // box came from the file's face regions, not the detector
  std::string name;
  bool redact = true;
};

struct DetectOptions {
  float score = 0.6f;     // YuNet confidence threshold
  int minFace = 16;       // smallest face side kept, in original pixels
  int detail = 4096;      // long side of the fine pass; 0 = full resolution
  int tile = 1280;        // tile size for the fine pass
};

class Detector {
 public:
  explicit Detector(float scoreThreshold);
  std::vector<Face> detect(const cv::Mat& bgr, const DetectOptions& opt);

 private:
  std::vector<Face> runPass(const cv::Mat& bgr, double scale, int tile, float score);
  std::vector<uchar> model_;
  float score_;
};

std::vector<Face> mergeFaces(std::vector<Face> faces, float iouThreshold);
float iou(const cv::Rect2f& a, const cv::Rect2f& b);

enum class Style { Blur, Pixelate, Box, Outline };
bool parseStyle(const std::string& s, Style& out);

// Expands a face box by `pad` (fraction of its size) on every side, clamped to the image.
cv::Rect padBox(const cv::Rect2f& box, float pad, const cv::Size& size);

void redactFace(cv::Mat& img, const cv::Rect2f& box, Style style, float pad);

}  // namespace fb
