dnl PASIC is built with CMake, not with phpize's own rules. This file lets
dnl `phpize && ./configure && make && make install` (and so PIE, through
dnl composer.json's php-ext.build-path) drive that build: configure checks
dnl the tools, and `make` runs CMake on the repository one level up.
dnl
dnl Requirements: clang with libc++ and its module sources (clang 21 is
dnl tested), CMake 3.28 or later, Ninja, and PHP 8.4 (NTS).

PHP_ARG_ENABLE([pasic],
  [whether to enable PASIC],
  [AS_HELP_STRING([--enable-pasic], [Enable PASIC, the BASIC compiler for the Zend VM])],
  [yes])

if test "$PHP_PASIC" != "no"; then
  pasic_hint="
PASIC is built with CMake and clang/libc++ (C++ modules), which most systems
do not have installed. Pre-built binaries for PHP 8.4 (NTS) on Linux x86_64 and
arm64 (glibc) are attached to the GitHub releases, and PIE uses them when one
matches your system:
    https://github.com/johannes/pasic/releases
The binaries need a glibc at least as new as the one they were built with
(see the release notes). To build from source, see
    https://github.com/johannes/pasic#building-and-testing"

  pasic_fail() {
    AC_MSG_RESULT([no])
    AC_MSG_ERROR([$1
$pasic_hint])
  }

  AC_MSG_CHECKING([for PHP 8.4])
  pasic_vernum=`$PHP_CONFIG --vernum 2>/dev/null`
  if test -z "$pasic_vernum" || test "$pasic_vernum" -lt 80400 || test "$pasic_vernum" -ge 80500; then
    pasic_fail "PASIC needs PHP 8.4, found `$PHP_CONFIG --version 2>/dev/null`."
  fi
  AC_MSG_RESULT([yes])

  AC_MSG_CHECKING([for CMake 3.28 or later])
  dnl major * 1000 + minor, e.g. 3028 for 3.28
  pasic_cmake=`cmake --version 2>/dev/null | sed -n 's/^cmake version \([[0-9]]*\)\.\([[0-9]]*\).*/\1 \2/p' | awk '{ print $[]1 * 1000 + $[]2 }'`
  if test -z "$pasic_cmake" || test "$pasic_cmake" -lt 3028; then
    pasic_fail "PASIC needs CMake 3.28 or later."
  fi
  AC_MSG_RESULT([yes])

  AC_MSG_CHECKING([for Ninja])
  if ! ninja --version >/dev/null 2>&1; then
    pasic_fail "PASIC needs Ninja (ninja-build)."
  fi
  AC_MSG_RESULT([yes])

  AC_MSG_CHECKING([for clang with libc++ module sources])
  pasic_cxx=$CXX
  case `$pasic_cxx --version 2>/dev/null` in
    *clang*) ;;
    *) pasic_cxx=`command -v clang++ 2>/dev/null` ;;
  esac
  pasic_json=`$pasic_cxx -stdlib=libc++ -print-file-name=libc++.modules.json 2>/dev/null`
  case $pasic_json in
    /*) test -f "$pasic_json" || pasic_json= ;;
    *) pasic_json= ;;
  esac
  if test -z "$pasic_cxx" || test -z "$pasic_json"; then
    pasic_fail "PASIC needs clang++ with libc++ and its module sources (libc++.modules.json; Debian/Ubuntu: libc++-dev from apt.llvm.org). Set CXX to choose the compiler."
  fi
  AC_MSG_RESULT([$pasic_cxx])

  PASIC_CXX=$pasic_cxx
  dnl ext_srcdir and ext_builddir are set by PHP_NEW_EXTENSION, unused here.
  ext_srcdir=$abs_srcdir
  ext_builddir=$abs_builddir
  PASIC_SRCDIR=`cd "$ext_srcdir/.." && pwd`
  PHP_SUBST([PASIC_CXX])
  PHP_SUBST([PASIC_SRCDIR])
  PHP_SUBST([PHP_CONFIG])

  dnl No PHP_NEW_EXTENSION: the module is built by CMake (Makefile.frag) and
  dnl installed by phpize's install-modules rule from modules/.
  PHP_MODULES='$(phplibdir)/pasic.so'
  PHP_ADD_MAKEFILE_FRAGMENT
fi
