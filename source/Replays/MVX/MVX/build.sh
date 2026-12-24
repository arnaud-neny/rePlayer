#!/bin/sh
# Linux/macOS build.   ./build.sh            library + test driver (ACM is a Windows API: here ACM samples decode to silence)
#                      ./build.sh test       also builds build/mvx_test64_fake (byte-copy ACM stand-in, used by the verification suite)
#                      ./build.sh sanitize   builds the loader fuzz test (ASan+UBSan) and the parallel-instance test (TSan)
set -e
cd "$(dirname "$0")"
CXX=${CXX:-g++}
FLAGS="-std=c++17 -O2 -ffp-contract=off -fno-fast-math -Wall -Wextra -Wno-unused-parameter -Iinclude -Isrc"
mkdir -p build
if [ "$1" = "test" ]; then
  $CXX $FLAGS -DMVX_NO_PORTABLE_ACM src/*.cpp tests/acm_fake.cpp tests/driver64.cpp -o build/mvx_test64_fake
  echo "built build/mvx_test64_fake"
fi
if [ "$1" = "sanitize" ]; then
  $CXX -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -DMVX_NO_PORTABLE_ACM -Iinclude -Isrc src/*.cpp tests/acm_fake.cpp tests/test_loader.cpp -o build/test_loader
  $CXX -std=c++17 -O1 -g -fsanitize=thread -DMVX_NO_PORTABLE_ACM -Iinclude -Isrc src/*.cpp tests/acm_fake.cpp tests/test_instances.cpp -o build/test_instances -pthread
  echo "built build/test_loader (run: ./build/test_loader DIR_WITH_MVM_FILES) and build/test_instances (run: ./build/test_instances DIR [seconds])"
fi
$CXX $FLAGS src/*.cpp tests/driver64.cpp -o build/mvx_test64
$CXX $FLAGS -Isrc tests/normalize.cpp src/mvxSongFormat.cpp src/mvxMachineList.cpp -o build/normalize
echo "built build/mvx_test64, build/normalize"
