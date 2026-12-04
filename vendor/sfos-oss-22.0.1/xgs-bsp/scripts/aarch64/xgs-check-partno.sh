#!/bin/bash

partno=$(xgs-platform npu0.assembly.partno | cut -d= -f2)
if [ "x$partno" = "x" ]; then
    echo "Error! xgs-platform could not find partno"
    exit 1
fi
upartno=$(fw_printenv -n partno)
if [ "x$upartno" = "x" ]; then
    echo "Writing partno $partno to uboot environment."
    fw_setenv partno "$partno"
fi
upartno=$(fw_printenv -n partno)
if [ "x$upartno" != "x$partno" ]; then
    echo "Writing partno $partno to uboot environment."
    fw_setenv partno "$partno"
fi
