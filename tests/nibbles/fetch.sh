#!/bin/sh
# Downloads NIBBLES.BAS (Microsoft's QBasic 1.1 sample game) for the NIBBLES
# regression test. The program is copyrighted by Microsoft and is not part of
# this repository; it is stored next to this script and ignored by git.
set -eu
dir=$(dirname "$0")
url=https://raw.githubusercontent.com/tangentstorm/tangentlabs/master/qbasic/NIBBLES.BAS
curl -fsSL "$url" -o "$dir/NIBBLES.BAS"
echo "saved $dir/NIBBLES.BAS"
