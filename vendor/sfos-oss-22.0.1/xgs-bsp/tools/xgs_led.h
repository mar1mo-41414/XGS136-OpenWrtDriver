/*
 * Copyright 2020 Sophos
 */

#ifndef __XGS_LED_H__
#define __XGS_LED_H__

#include <xgs_sff.h>

#define XGS_LED_QUEUE_PERMISSIONS	0660
#define XGS_LED_MAX_MESSAGES	10
#define XGS_LED_MAX_MSG_SIZE	XGS_SFF_MAX_MSG_SIZE
#define XGS_LED_MSG_BUFFER_SIZE	(XGS_LED_MAX_MSG_SIZE + 10)
#define XGS_LED_MSG_Q_NAME XGS_SFF_MSG_Q_NAME

#endif
