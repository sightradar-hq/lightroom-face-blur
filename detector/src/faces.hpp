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
  bool hasPoints = false;  // right eye, left eye, nose, right and left mouth corner
  cv::Point2f point[5];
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

enum class Style { Soft, Strong, Pixelate, Box, Outline };
bool parseStyle(const std::string& s, Style& out);

// Hides one face in place: 8 or 16 bit, 1, 3 or 4 channels (transparency is kept).
// Blur and pixelate follow an oval that is turned with the head; the solid box is
// a rectangle. `margin` widens the cover on every side, as a share of the face.
// Same shape and strengths as SightRadar face-kit 0.1.9 (src/redact.ts).
void redactFace(cv::Mat& img, const Face& face, Style style, float margin);

// Small grey copy of a face area, and the check that covering really changed it.
cv::Mat faceSample(const cv::Mat& img, const cv::Rect2f& box);
bool isCovered(const cv::Mat& before, const cv::Mat& after);

}  // namespace fb
