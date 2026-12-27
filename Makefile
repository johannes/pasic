# Development container workflow (DESIGN.md section 21.3).
# The container runs as the calling user so build/ stays owned by you.

IMAGE  := pasic-dev
DOCKER := docker run --rm --user $(shell id -u):$(shell id -g) \
          -v "$(CURDIR)":/workspace -w /workspace $(IMAGE)

.PHONY: image build test update-golden shell clean

image:
	docker build -t $(IMAGE) .

build test:
	$(DOCKER) ./build.sh

update-golden:
	$(DOCKER) ./build.sh --update-golden

shell:
	docker run --rm -it --user $(shell id -u):$(shell id -g) \
	    -v "$(CURDIR)":/workspace -w /workspace $(IMAGE) bash

clean:
	rm -rf build
