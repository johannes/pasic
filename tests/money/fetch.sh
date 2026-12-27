#!/bin/sh
# Downloads MONEY.BAS (Microsoft's QBasic 1.1 sample program) for the
# MONEY regression test. The program is copyrighted by Microsoft and is not
# part of this repository; it is stored next to this script and ignored by git.
set -eu
dir=$(dirname "$0")
url=https://raw.githubusercontent.com/tangentstorm/tangentlabs/master/qbasic/MONEY.BAS
curl -fsSL "$url" -o "$dir/MONEY.BAS"
echo "saved $dir/MONEY.BAS"
