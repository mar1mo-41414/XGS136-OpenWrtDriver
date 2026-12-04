#!/bin/bash

function get_sem_version() {
	# echo sem version
	echo $(grep -v '^#' semver/semver.txt)
}

function get_oss_version() {
	# echo OSS upstream version
	# 1. fos oss component, it can be fetched from some file e.g.
	# echo $(grep -v '^#' ossver/ossver.txt), or from oss
	# base code or using custom logic
	# 2. for sfos proprietary component, echo null string
	echo ""
}
