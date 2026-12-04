ifneq ($(KERNELRELEASE),)
obj-m += rpcprog.o
else
KDIR ?= /lib/modules/`uname -r`/build
default:
	$(MAKE) -C $(KDIR) M=$(shell pwd) modules
endif
