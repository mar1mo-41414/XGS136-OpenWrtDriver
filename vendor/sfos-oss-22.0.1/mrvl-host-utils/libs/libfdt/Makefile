INCLUDES = -I.
CFLAGS = -Wall -Werror $(INCLUDES)

include Makefile.libfdt

libfdt.a: $(LIBFDT_OBJS)
	$(AR) rv $@ $^

clean:
	rm -f libfdt.a $(LIBFDT_OBJS)

