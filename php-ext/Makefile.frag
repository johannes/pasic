PASIC_BUILDDIR = $(top_builddir)/cmake-build

$(phplibdir)/pasic.so:
	@cmake -S "$(PASIC_SRCDIR)" -B "$(PASIC_BUILDDIR)" -G Ninja \
		-DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER="$(PASIC_CXX)" -DPHP_CONFIG="$(PHP_CONFIG)" \
	&& cmake --build "$(PASIC_BUILDDIR)" --target pasic_php \
	&& mkdir -p "$(phplibdir)" && cp "$(PASIC_BUILDDIR)/src/pasic.so" $@ \
	|| { echo; \
	     echo "Building PASIC with CMake failed (see above). PASIC needs clang 21 with libc++"; \
	     echo "module sources; pre-built binaries for PHP 8.4 on Linux x86_64 and arm64 are at"; \
	     echo "    https://github.com/johannes/pasic/releases"; \
	     echo; exit 1; }
