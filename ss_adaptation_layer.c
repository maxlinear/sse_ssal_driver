/*******************************************************************************

  Copyright (C) 2021-2026  MaxLinear, Inc.

  For licensing information, see the file 'LICENSE' in the root folder of
  this software module.

*******************************************************************************/

#include "ss_adaptation_layer.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Maxlinear Inc.");
MODULE_DESCRIPTION("SSAL Driver");

static struct device *iccpool_dev;

#ifdef SSAL_DEBUG
static void dump_icc_msg(icc_msg_t * dump_msg)
{
    int i = 0;

	if (!dump_msg)
		return;

    pr_info(" Source Client ID %d \n", dump_msg->src_client_id);
    pr_info(" Dest CLient ID %d \n", dump_msg->dst_client_id);
    pr_info(" Message ID %x \n", dump_msg->msg_id);
    pr_info(" Attributes %d \n", dump_msg->param_attr);
    for(i = 0; i < MAX_UPSTRM_DATAWORDS; i++) {
        pr_info("params @%x value %x \n", i, dump_msg->param[i]);
    }
    return;
}
#endif

static inline void construct_reply_icc_msg(icc_msg_t * reply_msg,
                                           icc_msg_t * recv_msg)
{
    memset(reply_msg, 0, sizeof(icc_msg_t));
    memcpy(&reply_msg->icc_flags, &recv_msg->icc_flags, sizeof(icc_flags_t));
    memcpy(&reply_msg->seq_num, &recv_msg->seq_num, sizeof(icc_msg_seq_num_t));
    reply_msg->src_client_id = SSD;
    reply_msg->dst_client_id = SECURE_STORAGE;
    reply_msg->msg_id = SS_SSAL_CREATE_RES + recv_msg->msg_id;
    reply_msg->param[ICC_PARAM_0] = 0;
    switch (recv_msg->msg_id) {
        case SS_SSAL_RETRIEVE:
            reply_msg->param[ICC_PARAM_1] = recv_msg->param[ICC_PARAM_2];
            break;
        default:
            break;
    }
    return;
}

static inline void convert2hex(unsigned char *src, unsigned char *dest,
                               unsigned int nDatalen)
{
    uint32_t iter = 0;
    if(!src || !dest || !nDatalen)
        return;
    while(iter < nDatalen) {
        sprintf((char *)(dest + iter * 2), "%02X", src[iter]);
        iter += 1;
    }
    dest[iter] = '\0';
    return;
}

static inline phys_addr_t icc_dma_to_phys(dma_addr_t dma_addr)
{
	phys_addr_t paddr;
#if KERNEL_VERSION(5, 11, 0) > LINUX_VERSION_CODE
	paddr = dma_to_phys(iccpool_dev, GET_DMA_ADDR(dma_addr));
#else
	paddr = dma_addr;
#endif

	return paddr;
}
static inline int construct_ssal_data(ssal_pvt_data_t *ssal_data,
		int dma_buf_sz, icc_msg_t *recv_msg)
{
    int ret = 0;
    char obj_id[(OBJ_ID_LEN * 2) + 1] = { 0 };
    void *virt_addr = NULL;
	phys_addr_t phy_addr;

	memset(ssal_data, 0, sizeof(ssal_pvt_data_t));
	dma_sync_single_for_cpu(iccpool_dev, GET_DMA_ADDR(recv_msg->param[ICC_PARAM_0]),
								dma_buf_sz, DMA_FROM_DEVICE);
	phy_addr = icc_dma_to_phys(recv_msg->param[ICC_PARAM_0]);
	virt_addr = phys_to_virt(phy_addr);
	if (recv_msg->param[ICC_PARAM_0]
		&& virt_addr
		&& ((recv_msg->param[ICC_PARAM_1] > 0) && (recv_msg->param[ICC_PARAM_1] <= OBJ_ID_LEN))) {
        /* Construct object name */
        convert2hex((char *)virt_addr, obj_id, recv_msg->param[ICC_PARAM_1]);
        ret = sprintf(ssal_data->obj_name, "%s%s", SSAL_MOUNT_PATH, obj_id);
#ifdef SSAL_DEBUG
        pr_info("Object id is [%s] \n", obj_id);
        pr_info("Object name is [%s] \n", ssal_data->obj_name);
#endif
    }

    switch (recv_msg->msg_id) {
        case SS_SSAL_OPEN:
        case SS_SSAL_DELETE_CLOSE:
            return (ret > 0) ? 0 : -1;
        default:
			if (recv_msg->param[ICC_PARAM_2]) {
				phy_addr = icc_dma_to_phys(recv_msg->param[ICC_PARAM_2]);
				ssal_data->cpdo = phys_to_virt(phy_addr);
			}
            ssal_data->cpdo_len = recv_msg->param[ICC_PARAM_3];
#ifdef SSAL_DEBUG
            pr_info("cpdo addr is [%p], cpdo len [%x]\n", ssal_data->cpdo,
                    ssal_data->cpdo_len);
#endif
            return ((ret > 0) && ssal_data->cpdo) ? 0 : -1;
    }
}

static inline void open_delete_file(ssal_pvt_data_t * ssal_data,
                                    icc_msg_t * icc_reply_msg, int oper)
{
    struct file *fp = NULL;
    struct inode *parent_inode = NULL;
    loff_t offset = 0;
    int flags = (oper & CREATE_FILE) ? O_RDWR | O_CREAT : O_RDONLY;
	int ret = 0;
#ifdef SSAL_DEBUG
    int i = 0;
#endif

    fp = filp_open(ssal_data->obj_name, flags, S_IRUSR | S_IWUSR);
    if(IS_ERR(fp)) {
        pr_info(" Failed to %s [%s] with error %ld\n",
               (oper & CREATE_FILE) ? "create" : "open", ssal_data->obj_name, PTR_ERR(fp));
    } else {
        if(!oper) {
            /* length of the file */
#ifdef SSAL_DEBUG
            pr_info(" file found with length -- %lld\n", fp->f_inode->i_size);
#endif
            icc_reply_msg->param[ICC_PARAM_0] = fp->f_inode->i_size;
            filp_close(fp, NULL);

        } else if(oper & CREATE_FILE) {
            if(ssal_data->cpdo && ssal_data->cpdo_len) {
#ifdef SSAL_DEBUG
                for(i = 0; i < ssal_data->cpdo_len; i++) {
                    printk("%x ", (unsigned char)((char *)ssal_data->cpdo)[i]);
                }
                printk("\n");
#endif
                ret =
                    kernel_write(fp, ssal_data->cpdo, ssal_data->cpdo_len,
                                 &offset);
                if(ret <= 0) {
                    pr_err("write failed - %d\r\n", ret);
                    ret = 0;
                }
                icc_reply_msg->param[ICC_PARAM_0] = ret;
#ifdef SSAL_DEBUG
                pr_info("no of bytes saved [%x] \n", ret);
#endif
            }
			filp_close(fp, NULL);
		} else if (oper & DELETE_FILE) {
			parent_inode = fp->f_path.dentry->d_parent->d_inode;
			inode_lock(parent_inode);
#if KERNEL_VERSION(5, 11, 0) > LINUX_VERSION_CODE
			ret = vfs_unlink(parent_inode, fp->f_path.dentry, NULL);
#else
			ret = vfs_unlink(&init_user_ns, parent_inode, fp->f_path.dentry, NULL);
#endif
			if (ret)
				pr_err("Failed to delete %s object\n", ssal_data->obj_name);

			icc_reply_msg->param[ICC_PARAM_0] = ret;
			inode_unlock(parent_inode);
		}
	}

	return;
}

static inline void save_load_data(ssal_pvt_data_t * ssal_data,
                                            icc_msg_t * icc_reply_msg, int oper)
{
	struct file *fp = NULL;
	loff_t offset = 0;
	int ret = 0;

	int flags = (oper & SAVE_DATA) ? O_WRONLY | O_TRUNC : O_RDONLY;

    if(ssal_data->cpdo && ssal_data->cpdo_len) {
        fp = filp_open(ssal_data->obj_name, flags, S_IRUSR | S_IWUSR);
        if(IS_ERR(fp)) {
            pr_err(" failed to ope a file [%s] -- %ld\n",
                    ssal_data->obj_name, PTR_ERR(fp));
            return;
        } else {
            if(oper & SAVE_DATA ) {
                ret =
                    kernel_write(fp, ssal_data->cpdo, ssal_data->cpdo_len,
                            &offset);
                if(ret <= 0) {
                    pr_err("No data to save \r\n");
                    ret = 0;
                }
#ifdef SSAL_DEBUG
                pr_info("no of bytes saved [%x] \n", ret);
#endif
            } else if(oper & LOAD_DATA) {
                ret =
                    kernel_read(fp, ssal_data->cpdo, ssal_data->cpdo_len,
                            &offset);
                if(ret <= 0) {
                    pr_err("Failed to read the data \r\n");
                    ret = 0;
                }
#ifdef SSAL_DEBUG
                pr_info("no of bytes read [%x] \n", ret);
#endif
            }
            icc_reply_msg->param[ICC_PARAM_0] = ret;
        }
        filp_close(fp, NULL);
    }
    return;
}

void pfn_ssal_callback(icc_wake_type wake_type)
{
	icc_msg_t icc_read_msg, reply_msg;
	ssal_pvt_data_t ssal_data;
	int dma_buf_sz = 0;
	int ret = 0;

    if((wake_type & ICC_READ)) {
        memset(&icc_read_msg, 0, sizeof(icc_msg_t));
        ret = icc_read(SSD, &icc_read_msg);
        if(ret < 0 || icc_read_msg.dst_client_id != SSD) {
            pr_crit("Read from icc device SST failed\n");
            return;
        }
#ifdef SSAL_DEBUG
        dump_icc_msg(&icc_read_msg);
#endif
    } else {
        return;
    }


	if (icc_read_msg.param[ICC_PARAM_3])
		dma_buf_sz = icc_read_msg.param[ICC_PARAM_3] + OFFSET;
	else
		dma_buf_sz = icc_read_msg.param[ICC_PARAM_1];

    /* Construct the reply icc msg */
    construct_reply_icc_msg(&reply_msg, &icc_read_msg);

    /* Construct the ssal private data from the received icc msg */
	if (construct_ssal_data(&ssal_data, dma_buf_sz, &icc_read_msg))
		goto finish;
#ifdef SSAL_DEBUG
    pr_info(" ##### Received message id : %d #####\n", icc_read_msg.msg_id);
#endif
    switch (icc_read_msg.msg_id) {
        case SS_SSAL_OPEN:
            /* Check for the object existence, if exists return length of the
               file else 0 */
            open_delete_file(&ssal_data, &reply_msg, 0);
            break;

        case SS_SSAL_CREATE:
            open_delete_file(&ssal_data, &reply_msg, CREATE_FILE);
            break;

        case SS_SSAL_SAVE:
            save_load_data(&ssal_data, &reply_msg, SAVE_DATA);
            break;

        case SS_SSAL_RETRIEVE:
            save_load_data(&ssal_data, &reply_msg, LOAD_DATA);
			dma_sync_single_for_device(iccpool_dev, GET_DMA_ADDR(icc_read_msg.param[ICC_PARAM_2]),
							icc_read_msg.param[ICC_PARAM_3], DMA_TO_DEVICE);
            break;

        case SS_SSAL_DELETE_CLOSE:
            open_delete_file(&ssal_data, &reply_msg, DELETE_FILE);
            break;

        default:
            pr_info(" ##### Received INVALID message id : %d #####\n",
                    icc_read_msg.msg_id);
            goto finish;
    }
 finish:
#ifdef SSAL_DEBUG
    dump_icc_msg(&reply_msg);
#endif
    icc_write(SSD, &reply_msg);
}

static int __init ssal_init_module(void)
{
    int ret = 0;

    ret = icc_open((struct inode *)SSD, NULL);
    if(ret < 0) {
        pr_err("ssal open ICC Failed for SSAL\n");
        goto out;
    }

    ret = icc_register_callback(SSD, &pfn_ssal_callback);
    if(ret < 0) {
        pr_err("CallBack Register with ICC Failed for SSAL\n");
        goto close_icc;
    }

	iccpool_dev = icc_get_genpool_dev();
	if (iccpool_dev == NULL) {
		pr_err("Failed to get the genpool dev\n");
		ret = -EFAULT;
		goto finish;
	}

	return ret;

finish:
	icc_unregister_callback(SSD);
close_icc:
	icc_close((struct inode *)SSD, NULL);
out:
	return ret;
}

static void __exit ssal_cleanup_module(void)
{
    icc_unregister_callback(SSD);
    icc_close((struct inode *)SSD, NULL);
    return;
}

module_init(ssal_init_module);
module_exit(ssal_cleanup_module);
