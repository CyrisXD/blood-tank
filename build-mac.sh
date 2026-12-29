#!/bin/bash
# Build the Mac preview and render a video: ./build-mac.sh [frames]
set -e; cd "$(dirname "$0")"; mkdir -p build
(cd core && blood build tank --emit staticlib --emit-header ../build/tank.h -o ../build/libtank-mac.a | cat)
clang -O2 -Wall -Ibuild -Ihost host/mac.c build/libtank-mac.a -o build/preview
build/preview "${1:-1380}" 8 /dev/stdout build/audio.raw | ffmpeg -v error -y -f rawvideo -pix_fmt rgba -s 1920x1080 -r 60 -i - \
  -c:v h264_videotoolbox -b:v 24M -pix_fmt yuv420p build/v.mp4
ffmpeg -v error -y -i build/v.mp4 -f s16le -ar 48000 -ac 2 -i build/audio.raw -c:v copy -c:a aac -b:a 192k -shortest build/preview.mp4
