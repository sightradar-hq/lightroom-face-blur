#!/usr/bin/env bash
# Builds a small static OpenCV (core, imgproc, imgcodecs, dnn, objdetect)
# for the faceblur CLI. Usage: build-opencv.sh <install-prefix> [extra cmake args...]
set -euo pipefail
PREFIX="$1"; shift || true
OPENCV_VERSION="${OPENCV_VERSION:-4.12.0}"
WORK="${OPENCV_WORK:-$(pwd)/_opencv}"
mkdir -p "$WORK"
if [ ! -d "$WORK/opencv-$OPENCV_VERSION" ]; then
  # git clone (archive downloads are rate-limited on CI runners), with retries
  for i in 1 2 3 4; do
    git clone -q --depth 1 --branch "$OPENCV_VERSION" https://github.com/opencv/opencv.git "$WORK/opencv-$OPENCV_VERSION" && break
    rm -rf "$WORK/opencv-$OPENCV_VERSION"; sleep $((i * 20))
  done
  [ -d "$WORK/opencv-$OPENCV_VERSION" ] || { echo "could not fetch OpenCV $OPENCV_VERSION" >&2; exit 1; }
fi
BUILD="$WORK/build-$(basename "$PREFIX")"
cmake -S "$WORK/opencv-$OPENCV_VERSION" -B "$BUILD" -G "${CMAKE_GENERATOR:-Unix Makefiles}" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" \
  -DBUILD_SHARED_LIBS=OFF -DBUILD_LIST=core,imgproc,imgcodecs,dnn,objdetect \
  -DBUILD_TESTS=OFF -DBUILD_PERF_TESTS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_DOCS=OFF -DBUILD_opencv_apps=OFF \
  -DBUILD_JAVA=OFF -DBUILD_opencv_python3=OFF -DBUILD_opencv_python2=OFF -DOPENCV_GENERATE_PKGCONFIG=OFF \
  -DOPENCV_FORCE_3RDPARTY_BUILD=ON -DBUILD_ZLIB=ON -DBUILD_JPEG=ON -DBUILD_PNG=ON -DBUILD_PROTOBUF=ON \
  -DWITH_JPEG=ON -DWITH_PNG=ON -DWITH_TIFF=OFF -DWITH_WEBP=OFF -DWITH_OPENJPEG=OFF -DWITH_JASPER=OFF \
  -DWITH_OPENEXR=OFF -DWITH_AVIF=OFF -DWITH_JPEGXL=OFF -DWITH_IMGCODEC_HDR=OFF -DWITH_IMGCODEC_SUNRASTER=OFF \
  -DWITH_IMGCODEC_PXM=OFF -DWITH_IMGCODEC_PFM=OFF -DWITH_IMGCODEC_GIF=OFF -DWITH_SPNG=OFF \
  -DWITH_IPP=OFF -DWITH_ITT=OFF -DWITH_OPENCL=OFF -DWITH_EIGEN=OFF -DWITH_LAPACK=OFF -DWITH_TBB=OFF \
  -DWITH_OPENMP=OFF -DWITH_FFMPEG=OFF -DWITH_GSTREAMER=OFF -DWITH_GTK=OFF -DWITH_QT=OFF -DWITH_V4L=OFF \
  -DWITH_1394=OFF -DWITH_VA=OFF -DWITH_VA_INTEL=OFF -DWITH_CUDA=OFF -DWITH_VULKAN=OFF -DWITH_ADE=OFF \
  -DWITH_FLATBUFFERS=OFF -DWITH_KLEIDICV=OFF -DWITH_PROTOBUF=ON -DWITH_WIN32UI=OFF -DWITH_DSHOW=OFF \
  -DWITH_MSMF=OFF -DWITH_AVFOUNDATION=OFF -DWITH_OBSENSOR=OFF -DOPENCV_DNN_OPENCL=OFF \
  -DWITH_CAROTENE=OFF -DWITH_QUIRC=OFF \
  "$@"
cmake --build "$BUILD" --config Release --parallel "${JOBS:-4}"
cmake --install "$BUILD" --config Release
