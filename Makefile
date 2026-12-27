.PHONY: docker-build

# Build PASIC in a clean dev container using build.sh
docker-build:
	docker run --rm -it -v "$(pwd)":/workspace pasic-dev /usr/bin/bash -c ./build.sh