# mvmdio-stats - MIB counter reader for the 88E6193X via /dev/mvmdio-uio
#
# Targets:
#   host          build for the build host (x86_64), talks to the real
#                 device node; useful for compile checks only
#   mock          build with the simulated switch transport
#   test          run the mock self test (selftest.sh)
#   aarch64       static cross build for the CN9131 target; needs
#                 aarch64-linux-gnu-gcc (or use `make cross-docker`)
#   cross-docker  run the aarch64 build inside the Debian 12 builder
#                 container

CFLAGS ?= -O2 -Wall -Wextra

host: mvmdio-stats.c
	$(CC) $(CFLAGS) -o mvmdio-stats.host mvmdio-stats.c -pthread

mock: mvmdio-stats.c
	$(CC) $(CFLAGS) -DMVMDIO_MOCK -o mvmdio-stats.mock mvmdio-stats.c -pthread

test: mock
	./selftest.sh ./mvmdio-stats.mock

aarch64: mvmdio-stats.c
	aarch64-linux-gnu-gcc -O2 -Wall -Wextra -static \
		-o mvmdio-stats.aarch64 mvmdio-stats.c -pthread

cross-docker:
	docker run --rm -v $(CURDIR):/src -w /src \
		tmhb-libmpv-builder:deb12 bash -c \
		"apt-get update -qq && apt-get install -y -qq gcc-aarch64-linux-gnu file && \
		 make aarch64 && file mvmdio-stats.aarch64"

clean:
	rm -f mvmdio-stats.host mvmdio-stats.mock mvmdio-stats.aarch64

.PHONY: host mock test aarch64 cross-docker clean
