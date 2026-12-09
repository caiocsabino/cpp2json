#!/bin/sh
# Builds and runs the test-suite plus the original sample (../main.cpp, unmodified) against the new header.
set -e
cd "$(dirname "$0")"
CXX=${CXX:-clang++}
for flags in "-std=c++17 -O2" "-std=c++20 -O2" "-std=c++17 -O1 -DCPP2JSON_NO_FP_CHARS -fsanitize=address,undefined"; do
  echo "== tests [$flags]"
  $CXX $flags -Wall -Wextra -I. tests/test_cpp2json.cpp -o /tmp/cpp2json_tests
  /tmp/cpp2json_tests
done
echo "== original sample (main.cpp must equal ../main.cpp)"; cmp main.cpp ../main.cpp
$CXX -std=c++17 -Wall -Wextra -I. main.cpp -o /tmp/cpp2json_sample
/tmp/cpp2json_sample | head -3 | cut -c1-100
