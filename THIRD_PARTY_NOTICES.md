# Third-party notices

The detector binaries (`bin/mac/faceblur`, `bin/win/faceblur.exe`) include:

| Component | Licence | Source |
| --- | --- | --- |
| YuNet face detection model (`face_detection_yunet_2023mar.onnx`), by Shiqi Yu and contributors, OpenCV Zoo | MIT | https://github.com/opencv/opencv_zoo/tree/main/models/face_detection_yunet |
| OpenCV 4.12 (core, imgproc, imgcodecs, dnn, objdetect, calib3d, features2d, flann) | Apache-2.0 | https://github.com/opencv/opencv |
| libjpeg-turbo (bundled by OpenCV) | IJG / BSD-3-Clause / zlib | https://libjpeg-turbo.org/ |
| libpng (bundled by OpenCV) | libpng licence | http://www.libpng.org/ |
| zlib (bundled by OpenCV) | zlib | https://zlib.net/ |
| Protocol Buffers (bundled by OpenCV's dnn module) | BSD-3-Clause | https://github.com/protocolbuffers/protobuf |

The YuNet licence text is in `detector/model/LICENSE-YuNet`. The OpenCV
Apache-2.0 licence is at https://github.com/opencv/opencv/blob/4.x/LICENSE.

YuNet was trained by its authors on a public research face dataset. The model
file itself is released under the MIT licence.
