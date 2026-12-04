CC = $(TOOL_PREFIX)gcc
GCC_ARCH=$(shell $(CC) -dumpmachine | cut -d"-" -f1)

.PHONY: install
install:
	$(MAKE) clean -C lib;
	$(MAKE) clean -C tools;
	$(MAKE) install -C lib;
	$(MAKE) install -C tools;
	$(MAKE) clean -C lib;
	$(MAKE) clean -C tools;
ifneq ($(GCC_ARCH),x86_64)
	$(MAKE) clean -C tools -f Makefile.nolib;
	$(MAKE) install -C tools -f Makefile.nolib;
	$(MAKE) clean -C tools -f Makefile.nolib;
endif

.PHONY: clean
clean:
	$(MAKE) clean -C lib;
	$(MAKE) clean -C tools;
	$(MAKE) clean -C tools -f Makefile.nolib;
