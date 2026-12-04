# mvmdio-reader - read-only /dev/mvmdio-uio multichip register reader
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

host: mvmdio-reader.c
	$(CC) $(CFLAGS) -o mvmdio-reader.host mvmdio-reader.c -pthread

mock: mvmdio-reader.c
	$(CC) $(CFLAGS) -DMVMDIO_MOCK -o mvmdio-reader.mock mvmdio-reader.c -pthread

test: mock
	./selftest.sh ./mvmdio-reader.mock

aarch64: mvmdio-reader.c
	aarch64-linux-gnu-gcc -O2 -Wall -Wextra -static \
		-o mvmdio-reader.aarch64 mvmdio-reader.c -pthread

cross-docker:
	docker run --rm -v $(CURDIR):/src -w /src \
		tmhb-libmpv-builder:deb12 bash -c \
		"apt-get update -qq && apt-get install -y -qq gcc-aarch64-linux-gnu file && \
		 make aarch64 && file mvmdio-reader.aarch64"

clean:
	rm -f mvmdio-reader.host mvmdio-reader.mock mvmdio-reader.aarch64

.PHONY: host mock test aarch64 cross-docker clean
