#!/bin/busybox ash

export NPU_SSH_KEY=${NPU_SSH_KEY:-/opt/sophos/keys/mvmgt.x86}
export IP_ADDR=$(xgs-arm-ip6-addr.sh)

ssh -i ${NPU_SSH_KEY} -o PasswordAuthentication=no -o StrictHostKeyChecking=no root@${IP_ADDR} "xgs-npu-diskstats.sh"
