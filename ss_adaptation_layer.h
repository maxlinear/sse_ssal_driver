/*******************************************************************************

 Copyright © 2021 MaxLinear, Inc.

  For licensing information, see the file 'LICENSE' in the root folder of
  this software module.

 *******************************************************************************/

#ifndef __SSAL_H__
#define __SSAL_H_

#include <linux/init.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/random.h>
#include <linux/wait.h>
#include <asm/uaccess.h>
#include <linux/uaccess.h>
#include <linux/fcntl.h>
#include <linux/fs.h>
#include <linux/syscalls.h>
#include <linux/file.h>
#include <linux/stat.h>
#include <linux/string.h>
#include <linux/err.h>
#include <linux/slab.h>
#include <linux/errno.h>
#include <linux/version.h>
#include "drv_icc.h"
#include "drv_mps.h"
#include <linux/genalloc.h>
#include <soc/mxl/mxl_sec.h>
#include <soc/mxl/mxl_gen_pool.h>
#include <linux/dma-direct.h>
#include <linux/platform_device.h>

#define SSAL_MOUNT_PATH "/securestore/"
#define OBJ_ID_LEN 32
#define OBJ_NAME_LEN 128

#define CREATE_FILE 0x01
#define DELETE_FILE 0x02
#define LOAD_DATA 0x04
#define SAVE_DATA 0x08

#define OFFSET	OBJ_NAME_LEN

enum icc_ssal_request {
    SS_SSAL_CREATE = 0,
    SS_SSAL_SAVE,
    SS_SSAL_RETRIEVE,
    SS_SSAL_DELETE_CLOSE,
    SS_SSAL_OPEN,
    SS_SSAL_CREATE_RES = 0x80,
    SS_SSAL_SAVE_RES,
    SS_SSAL_RETRIEVE_RES,
    SS_SSAL_DELETE_CLOSE_RES,
    SS_SSAL_OPEN_RES
};

typedef struct {
    char obj_name[OBJ_NAME_LEN];
    void *cpdo;
    uint32_t cpdo_len;
} ssal_pvt_data_t;

enum icc_params_idx {
	ICC_PARAM_0 = 0,
	ICC_PARAM_1,
	ICC_PARAM_2,
	ICC_PARAM_3
};

#endif
