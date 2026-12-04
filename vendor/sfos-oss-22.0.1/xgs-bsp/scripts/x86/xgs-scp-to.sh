#!/bin/busybox ash

NPU_SSH_KEY=${NPU_SSH_KEY:-/opt/sophos/keys/mvmgt.x86}
IP_ADDR=$(xgs-arm-ip6-addr.sh)

scp -i $NPU_SSH_KEY -o PasswordAuthentication=no -o StrictHostKeyChecking=no $* root@\[${IP_ADDR}\]:/tmp
