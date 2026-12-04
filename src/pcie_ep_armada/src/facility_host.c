// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2020) Marvell. */

#include <linux/delay.h>
#include <linux/device.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/kobject.h>
#include <linux/module.h>
#include <linux/msi.h>
#include <linux/of_irq.h>
#include <linux/pci.h>
#include <linux/printk.h>
#include <linux/sysfs.h>
#include <linux/version.h>

#include "barmap.h"
#include "facility_conf.h"
#include "mv_facility.h"

#define H2T_DBELL_WORK_MAX_RUN		60
#define BAR0_SIZE			(SZ_1M)
#define BAR2_SIZE			(SZ_16M)
#define BAR4_SIZE			(SZ_16M)

struct bar_info {
	u64			size;		/* bar size		*/
	u32			vf_stride_sz;	/* bar vf stride size	*/
};

static struct bar_info bar_inf[PCI_SRIOV_NUM_BARS] = {
	{ .size = BAR0_SIZE,	.vf_stride_sz = SZ_4K,	},
	{ .size = 0,		.vf_stride_sz = 0,	},
	{ .size = BAR2_SIZE,	.vf_stride_sz = SZ_64K,	},
	{ .size = 0,		.vf_stride_sz = 0,	},
	{ .size = BAR4_SIZE,	.vf_stride_sz = SZ_64K,	}, };

struct t2h_data {
	unsigned int		irq;		/* irq number		*/
	unsigned int		msix_id;	/* MSI-X entry id	*/
	char			name[DBELL_FULL_NAME_LEN];
};

struct fclt_dbell {
	unsigned int		h2t_nr;		/* h2t dbell number	*/
	struct dbell_msg	*h2t_msg;	/* h2t per msi idx db	*/

	unsigned int		t2h_nr;		/* t2h dbell number	*/
	struct t2h_data		*t2h_data;	/* t2h dbell msix_msg	*/
};

struct bar_addr {
	void __iomem		*vaddr;		/* virtual address	*/
	phys_addr_t		paddr;		/* physical address	*/
	unsigned long		size;		/* bar size		*/
};

/* facility data structure */
struct fclt {
	struct device		*dma_dev;	/* facility dma device	*/
	char			name[FACILITY_NAME_LEN + 1];
	uint64_t		flags;
	struct bar_addr		memmap;		/* facility bar map	*/
	struct fclts_conf	*fclts_cnf;	/* fclts manager ptr	*/
	struct fclt_dbell	dbells;		/* h2t/t2h dbells	*/
};

/* facilities manager data structure */
struct fclts_conf {
	struct device		*dev;		/* dev bound to fclts	*/
	struct bar_addr		shmem_bar[SHM_BAR_MAX];/* shared mem bar*/
	void 			*barmap_addr;	/* BAR2 barmap addr	*/
	struct bar_addr		trg_reg_bar;	/* target register bar	*/
	int			bars_mask;	/* pci bars mask	*/
	struct ctrl_map		*ctrl_map;	/* control facility map	*/
	struct delayed_work	fclt_work;	/* facility work	*/
	bool			conf_done;	/* facility config done	*/
	unsigned int		fclts_nr;	/* # of facilities	*/
	struct fclt		*fclts;		/* facilities array	*/
	int			h2t_dbell_w_nr; /* worker run times	*/
};


struct fclts_conf	*fclts_conf;		/* facilities manage db */
static struct kobject	*fclt_kobject;		/* sysfs kernel object	*/

struct t2h_data *facility_t2h_dbell_get(int handle, uint32_t dbell);
int mv_facility_conf_init(struct device *dev);
int mv_get_bar_vf_off(int bar_nr, u64 *bar_vf_off);
void mv_facility_conf_release(void);
void mv_facility_host_is_alive(int handle);
int mv_get_msi_id(int handle, uint32_t dbell, uint32_t *msi_id);
int mv_get_host_mapped_mem_base(u64 *host_virt_addr, size_t *host_mem_size);

/* helper routines */
static inline struct fclt *facility_get(int handle)
{
	if (handle < fclts_conf->fclts_nr && handle >= 0)
		return &fclts_conf->fclts[handle];
	else
		return ERR_PTR(-ENOENT);
}

static inline bool facility_conf_done(void)
{
	if (!fclts_conf)
		return false;

	if (fclts_conf->conf_done) {
		return true;
	} else {
		dev_err(fclts_conf->dev, "facility conf not done\n");
		return false;
	}
}

static inline int facility_get_config_idx(int type)
{
	int		i;

	/* find facility in configuration array */
	for (i = 0; i < ARRAY_SIZE(facilities); i++) {
		if (facilities[i].type == type)
			return i;
	}

	return -ENOENT;
}

static ssize_t facility_conf_show(struct kobject	*kobj,
				  struct kobj_attribute	*attr,
				  char			*buf)
{
	struct fclt		*fclt;
	struct ctrl_map		*ctrl_map;
	struct npu_bar_map	*barmap;
	struct dbell_msg	*dbell_msg;
	struct t2h_data		*dbell_data;
	int			fcl, dbell, off = 0;
	int buf_size = PAGE_SIZE - 1;

	barmap = (struct npu_bar_map *)fclts_conf->barmap_addr;

	off += snprintf(buf + off, buf_size - off, "Compile time configuration\n");
	off += snprintf(buf + off, buf_size - off, "~~~~~~~~~~~~~~~~~~~~~~~~~~\n");

	off += snprintf(buf + off, buf_size - off, "Barmap Version: major=%d minor=%d\n",
			barmap->version >> 16, barmap->version & 0xffff);

	off += snprintf(buf + off, buf_size - off, "barmap (count %ld)\n",
			ARRAY_SIZE(barmap->facility_map));

	for (fcl = 0; fcl < ARRAY_SIZE(barmap->facility_map); fcl++) {
		struct facility_bar_map	*fclt_map;

		fclt_map = &barmap->facility_map[fcl];
		off += snprintf(buf + off, buf_size - off,
			"%d) type %d BAR%d map [offset=%6x, size=%6x]\n",
			fcl,
			fclt_map->type,
			(fclt_map->bar == SHM_BAR0) ? 0 : 2,
			fclt_map->offset,
			fclt_map->size);
	}

	off += snprintf(buf + off, buf_size - off, "facilities (count %ld)\n",
			ARRAY_SIZE(facilities));

	for (fcl = 0; fcl < ARRAY_SIZE(facilities); fcl++) {
		off += snprintf(buf + off, buf_size - off,
			"%d) %-15s : type %d dbell [h2t=%d t2h=%d] "
			"dma eng %d flags=0x%llx\n", fcl,
			(strlen(facilities[fcl].name) == 0) ?
				"empty fclt name" : facilities[fcl].name,
			facilities[fcl].type,
			facilities[fcl].num_h2t_dbells,
			facilities[fcl].num_t2h_dbells,
			facilities[fcl].dma_eng_nr,
			facilities[fcl].flags);
	}

	off += snprintf(buf + off, buf_size - off, "\nRun time configuration\n");
	off += snprintf(buf + off, buf_size - off, "~~~~~~~~~~~~~~~~~~~~~~\n");

	ctrl_map = fclts_conf->ctrl_map;

	off += snprintf(buf + off, buf_size - off,
			"bar0 [virt %pK phys %#llx size 0x%lx]\n",
			fclts_conf->shmem_bar[SHM_BAR0].vaddr,
			fclts_conf->shmem_bar[SHM_BAR0].paddr,
			fclts_conf->shmem_bar[SHM_BAR0].size);

	off += snprintf(buf + off, buf_size - off,
			"bar2 [virt %pK phys %#llx size 0x%lx]\n",
			fclts_conf->shmem_bar[SHM_BAR2].vaddr,
			fclts_conf->shmem_bar[SHM_BAR2].paddr,
			fclts_conf->shmem_bar[SHM_BAR2].size);

	off += snprintf(buf + off, buf_size - off,
			"bar4 target reg [virt %pK phys %#llx size 0x%lx]\n",
			fclts_conf->trg_reg_bar.vaddr,
			fclts_conf->trg_reg_bar.paddr,
			fclts_conf->trg_reg_bar.size);

	off += snprintf(buf + off, buf_size - off,
			"barmap virt %pK\n",
			fclts_conf->barmap_addr);

	off += snprintf(buf + off, buf_size - off,
			"facilities count %d handshake 0x%x conf_done %s\n",
			fclts_conf->fclts_nr,
			ctrl_map->handshake,
			(fclts_conf->conf_done) ? "yes" : "no");

	/* traverse all facilities */
	for (fcl = 0; fcl < fclts_conf->fclts_nr; fcl++) {
		fclt = &fclts_conf->fclts[fcl];

		off += snprintf(buf + off, buf_size - off,
				"%d) %-15s\n================\n",
				fcl, fclt->name);

		off += snprintf(buf + off, buf_size - off,
			"   memmap virt: %pK phys: %llx size 0x%lx\n",
			fclt->memmap.vaddr,
			fclt->memmap.paddr,
			fclt->memmap.size);

		if (fclt->dbells.t2h_nr) {
			off += snprintf(buf + off, buf_size - off,
				       "   t2h dbell count %d\n",
				       fclt->dbells.t2h_nr);

			for (dbell = 0; dbell < fclt->dbells.t2h_nr; dbell++) {
				dbell_data = &fclt->dbells.t2h_data[dbell];

				off += snprintf(buf + off, buf_size - off,
						"\t%d) %s irq# %d\n",
						dbell,
						dbell_data->name,
						dbell_data->irq);
			}
		}

		if (fclt->dbells.h2t_nr) {
			off += snprintf(buf + off, buf_size - off,
					"   h2t dbell count %d\n",
					fclt->dbells.h2t_nr);

			for (dbell = 0; dbell < fclt->dbells.h2t_nr; dbell++) {
				dbell_msg = &fclt->dbells.h2t_msg[dbell];

				off += snprintf(buf + off, buf_size - off,
						"\t%d) msi addr %llx data %x\n",
						dbell,
						dbell_msg->address,
						dbell_msg->data);
			}
		}
	}

	off += snprintf(buf + off, buf_size - off,
			"\nbarmap h2t dbells\n=================\n");

	for (dbell = 0; dbell < ctrl_map->h2t_dbell_cnt; dbell++) {
		dbell_msg = &ctrl_map->h2t_dbell_msg[dbell];

		off += snprintf(buf + off, buf_size - off,
				"  %d) addr %llx data %x\n",
				dbell,
				dbell_msg->address,
				dbell_msg->data);
	}

	off += snprintf(buf + off, buf_size - off, "\nh2t dbell worker remain run # %d\n",
			fclts_conf->h2t_dbell_w_nr);

	return off;
}
static struct kobj_attribute fclt_attribute =
			__ATTR(dump_conf, 0400, facility_conf_show, NULL);

static int facility_sysfs_init(struct fclts_conf *fclts_cnf)
{
	int	ret;

	fclt_kobject = kobject_create_and_add("facility", kernel_kobj);
	if (!fclt_kobject) {
		dev_err(fclts_cnf->dev,
			"facility failed to alloc sysfs object\n");
		return PTR_ERR(fclt_kobject);
	}

	ret = sysfs_create_file(fclt_kobject, &fclt_attribute.attr);
	if (ret) {
		dev_err(fclts_cnf->dev, "failed create /sys/kernel/facility\n");
		return ret;
	}
	return 0;
}

static inline void facility_sysfs_release(void)
{
	sysfs_remove_file(fclt_kobject, &fclt_attribute.attr);

	kobject_del(fclt_kobject);
}

static int facility_facilities_init(struct fclts_conf *fclts_cnf)
{
	struct npu_bar_map	*barmap;
	struct fclt		*fclt;
	int			fcl, i;
	u64			host_addr;

	barmap = (struct npu_bar_map*)fclts_cnf->barmap_addr;

	/* set the max facility size */
	fclts_cnf->fclts_nr = MV_FACILITY_COUNT;

	dev_info(fclts_cnf->dev, "fclts_cnf->fclts_nr=%d\n",
		fclts_cnf->fclts_nr);

	/* alloc facilities runtime data structure */
	fclts_cnf->fclts = kzalloc(fclts_cnf->fclts_nr * sizeof(*fclts_cnf->fclts),
				   GFP_KERNEL);
	if (!fclts_cnf->fclts) {
		dev_err(fclts_cnf->dev, "failed to alloc mem\n");
		return -ENOMEM;
	}

	/* set facility data structure basic configs */
	for (fcl = 0; fcl < fclts_cnf->fclts_nr; fcl++) {
		struct facility_bar_map	*fclt_map;
		int fcl_cnf_idx;

		/* find facility in configuration array */
		fcl_cnf_idx = facility_get_config_idx(fcl);
		if (fcl_cnf_idx < 0) {
			dev_warn(fclts_cnf->dev,
				 "skipping facility %d not in config\n", fcl);
			continue;
		}

		fclt = &fclts_cnf->fclts[fcl];

		/* set facility container pointer */
		fclt->fclts_cnf = fclts_cnf;

		/* dma device is the host ep device */
		fclt->dma_dev = fclts_cnf->dev;

		strncpy(fclt->name, facilities[fcl_cnf_idx].name,
			FACILITY_NAME_LEN);
		fclt->name[FACILITY_NAME_LEN] = '\0';

		fclt->flags = facilities[fcl_cnf_idx].flags;

		/* find facility in barmap array */
		for (i = 0; i < ARRAY_SIZE(barmap->facility_map); i++) {
			if (barmap->facility_map[i].type == fcl)
				break;
		}

		if (i == ARRAY_SIZE(barmap->facility_map)) {
			dev_warn(fclts_cnf->dev,
				 "skipping facility %d not in barmap\n", fcl);
			continue;
		}

		fclt_map = &barmap->facility_map[i];

		/* update addresses based on barmap */
		fclt->memmap.paddr = fclts_cnf->shmem_bar[fclt_map->bar].paddr +
					fclt_map->offset;
		host_addr = (u64)fclts_cnf->shmem_bar[fclt_map->bar].vaddr +
					fclt_map->offset;
		fclt->memmap.vaddr = (void*)host_addr;
		fclt->memmap.size = fclt_map->size;
	}
	return 0;
}

static inline void facility_facilities_release(struct fclts_conf *fclts_cnf)
{
	kfree(fclts_conf->fclts);
}

static int facility_t2h_dbell_init(struct fclts_conf *fclts_cnf)
{
	struct device		*dev;
	struct pci_dev		*pci_dev;
	struct fclt_dbell	*fclt_dbell;
	int			fcl, dbell, total_dbells = 0, nvec;
	int			alloc_size, dbell_nr, i;

	dev = fclts_cnf->dev;
	pci_dev = container_of(dev, struct pci_dev, dev);

	/* allocate per facility */
	for (fcl = 0; fcl < fclts_cnf->fclts_nr; fcl++) {
		int fcl_cnf_idx;

		/* find facility in configuration array */
		fcl_cnf_idx = facility_get_config_idx(fcl);
		if (fcl_cnf_idx < 0)
			continue;

		dbell_nr = facilities[fcl_cnf_idx].num_t2h_dbells;

		if (!dbell_nr)
			continue;

		fclt_dbell = &fclts_cnf->fclts[fcl].dbells;

		fclt_dbell->t2h_nr = dbell_nr;
		alloc_size = dbell_nr * sizeof(*fclt_dbell->t2h_data);
		fclt_dbell->t2h_data = kzalloc(alloc_size, GFP_KERNEL);
		if (!fclt_dbell->t2h_data)
			return -ENOMEM;

		for (i = 0; i < dbell_nr; i++)
			fclt_dbell->t2h_data[i].msix_id = i + total_dbells;

		total_dbells += dbell_nr;
	}

	/* No doorbels, return */
	if (!total_dbells)
		return 0;

	nvec = pci_alloc_irq_vectors(pci_dev, total_dbells, total_dbells, PCI_IRQ_MSIX);
	if (nvec < 0) {
		dev_err(dev, "t2h %d dbell unavailable, err %d\n",
			total_dbells, nvec);
		return -EFAULT;
	}

	if (nvec != total_dbells) {
		dev_err(dev, "t2h dbell requested %d, got %d\n",
			total_dbells, nvec);
		return -EFAULT;
	}

	dbell_nr = 0;
	for (fcl = 0; fcl < fclts_cnf->fclts_nr; fcl++) {
		fclt_dbell = &fclts_cnf->fclts[fcl].dbells;

		for (dbell = 0; dbell < fclt_dbell->t2h_nr; dbell++) {
			snprintf(fclt_dbell->t2h_data[dbell].name, DBELL_FULL_NAME_LEN,
				"%.*s-db%d", DBELL_NAME_LEN,
				fclts_cnf->fclts[fcl].name, dbell);

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 8, 0))
			fclt_dbell->t2h_data[dbell].irq = pci_irq_vector(pci_dev,
								     dbell_nr);
#else
			fclt_dbell->t2h_data[dbell].irq = pci_dev->irq;
#endif
			dev_err(dev, "using t2h irq vec: %d\n",
				fclt_dbell->t2h_data[dbell].irq);
			dbell_nr++;
		}
	}

	if (nvec != dbell_nr) {
		dev_err(dev, "%s nvec(%d) != dbell_nr(%d)\n", __func__,
			nvec, dbell_nr);
	}

	return 0;
}

static void facility_t2h_dbell_release(struct fclts_conf *fclts_cnf)
{
	struct fclt_dbell	*fclt_dbell;
	struct pci_dev		*pci_dev = to_pci_dev(fclts_cnf->dev);
	int			fcl;

	pci_free_irq_vectors(pci_dev);

	for (fcl = 0; fcl < fclts_cnf->fclts_nr; fcl++) {
		fclt_dbell = &fclts_cnf->fclts[fcl].dbells;

		kfree(fclt_dbell->t2h_data);
	}
}

struct t2h_data *facility_t2h_dbell_get(int handle, uint32_t dbell)
{
	struct fclts_conf	*fclts_cnf;
	struct fclt		*fclt = facility_get(handle);

	if (IS_ERR(fclt))
		return ERR_PTR(-ENOENT);

	fclts_cnf = fclt->fclts_cnf;

	if (!facility_conf_done()) {
		dev_err(fclts_cnf->dev, "free_dbell_irq !conf_done\n");
		return ERR_PTR(-EAGAIN);
	}

	if (dbell >= fclt->dbells.t2h_nr) {
		dev_err(fclts_cnf->dev,
			"Invalid dbell %d for facility %s\n",
			dbell, fclt->name);
		return ERR_PTR(-EINVAL);
	}

	return &fclt->dbells.t2h_data[dbell];
}

static int facility_h2t_dbell_init(struct fclts_conf *fclts_cnf)
{
	struct device		*dev;
	struct fclt_dbell	*fclt_dbell;
	int			fcl, alloc_size, dbell_nr;
	u64			trgt_reg_addr;

	dev = fclts_cnf->dev;
	trgt_reg_addr = (u64)fclts_cnf->trg_reg_bar.vaddr;

	if (!trgt_reg_addr) {
		dev_err(dev, "trgt_reg_addr is NULL\n");
		return -EFAULT;
	}

	/* traverse all h2t dbells */
	for (fcl = 0; fcl < fclts_cnf->fclts_nr; fcl++) {
		int fcl_cnf_idx;

		/* find facility in configuration array */
		fcl_cnf_idx = facility_get_config_idx(fcl);
		if (fcl_cnf_idx < 0)
			continue;

		dbell_nr = facilities[fcl_cnf_idx].num_h2t_dbells;

		if (!dbell_nr)
			continue;

		fclt_dbell = &fclts_cnf->fclts[fcl].dbells;

		fclt_dbell->h2t_nr = dbell_nr;
		alloc_size = dbell_nr * sizeof(*fclt_dbell->h2t_msg);
		fclt_dbell->h2t_msg = kzalloc(alloc_size, GFP_KERNEL);
		if (!fclt_dbell->h2t_msg)
			return -ENOMEM;
	}

	/*set h2t worker max runs */
	fclts_cnf->h2t_dbell_w_nr = H2T_DBELL_WORK_MAX_RUN;

	return 0;
}

static void facility_h2t_dbell_release(struct fclts_conf *fclts_cnf)
{
	struct fclt_dbell	*fclt_dbell;
	int			fcl;

	for (fcl = 0; fcl < fclts_cnf->fclts_nr; fcl++) {
		fclt_dbell = &fclts_cnf->fclts[fcl].dbells;

		kfree(fclt_dbell->h2t_msg);
	}
}

static void facility_h2t_dbell_worker(struct work_struct *work)
{
	struct fclts_conf	*fclts_cnf;
	struct fclt		*fclt;
	struct ctrl_map		*ctrl_map;
	int			fcl, dbell, dbell_nr,
				dbell_miss_nr =0, vec_id = 0;
	struct dbell_msg	*dbell_msg;
	struct dbell_msg	*map_dbell;
	u64			trgt_reg_addr;

	fclts_cnf = container_of(work, struct fclts_conf, fclt_work.work);

	/* wait for first h2t dbell to be assigned */
	if (!(fclts_cnf->ctrl_map->handshake & CTRL_FCLT_TRGT_H2T_DBELL)) {
		dev_dbg(fclts_cnf->dev, "waiting for trgt h2t hshake:0x%x\n",
			fclts_cnf->ctrl_map->handshake);
		schedule_delayed_work(&fclts_cnf->fclt_work, HZ);
		return;
	}

	/* at least one h2t dbell was set */
	trgt_reg_addr = (u64)fclts_cnf->trg_reg_bar.vaddr;
	ctrl_map = fclts_conf->ctrl_map;

	/* traverse all h2t dbells */
	for (fcl = 0; fcl < fclts_cnf->fclts_nr; fcl++) {
		fclt = &fclts_cnf->fclts[fcl];
		dbell_nr = fclt->dbells.h2t_nr;

		/* set local dbell address and data */
		for (dbell = 0; dbell < dbell_nr; dbell++, vec_id++) {
			map_dbell = &ctrl_map->h2t_dbell_msg[vec_id];
			dbell_msg = &fclt->dbells.h2t_msg[dbell];

			if (!map_dbell->address) {
				dev_dbg(fclts_cnf->dev,
					"facility %d h2t dbell %d NULL address\n",
					fcl, dbell);
				dbell_miss_nr++;
				continue;
			}

			/* copy msi address/data to local h2t dbell */
			dbell_msg->data = map_dbell->data;
			dbell_msg->address = map_dbell->address + trgt_reg_addr;
		}
	}

	/* we wait for target dbell to be set */
	if (dbell_miss_nr) {
		dev_dbg(fclts_cnf->dev,
			"waiting for h2t dbell, missing %d total dbells %d\n",
			dbell_miss_nr, vec_id);

		/* decrement the worker run times */
		fclts_cnf->h2t_dbell_w_nr--;

		if (fclts_cnf->h2t_dbell_w_nr) {
			schedule_delayed_work(&fclts_cnf->fclt_work, HZ);

			return;
		}
		/* worker runs exhausted, we give up */
		dev_err(fclts_cnf->dev,
			"h2t dbell worker stopped, missing %d total dbells %d\n",
			dbell_miss_nr, vec_id);
		return;
	}

	/* all h2t dbells set */
	dev_info(fclts_cnf->dev,
		"facility finished setting all %d Host => Target doorbells\n",
		vec_id);
}


int mv_get_bar_vf_off(int bar_nr, u64 *bar_vf_off)
{
	struct device		*dev;
	struct pci_dev		*pci_dev;
	u32			bar_addr_l, bar_addr_h = 0;
	u64			bar_mask;
	int			ret, pos, where;

	if (!facility_conf_done())
		return -EAGAIN;

	if (!bar_vf_off)
		return -EINVAL;

	dev = fclts_conf->dev;
	pci_dev = to_pci_dev(dev);

	pos = pci_find_ext_capability(pci_dev, PCI_EXT_CAP_ID_SRIOV);
	if (!pos) {
		dev_err(dev, "SR-IOV capability extension not found!\n");

		return -ENODEV;
	}

	if (bar_nr >= PCI_SRIOV_NUM_BARS) {
		dev_err(dev, "invalid BAR number %d\n", bar_nr);

		return -EINVAL;
	}

	if (!bar_inf[bar_nr].size) {
		dev_err(dev, "unsupported BAR number %d\n", bar_nr);

		return -EINVAL;
	}

	where = pos + PCI_SRIOV_BAR + bar_nr * 4;
	ret = pci_read_config_dword(pci_dev, where, &bar_addr_l);
	if (ret) {
		dev_err(dev, "Unable to read SR-IOV extension BAR%d\n", bar_nr);
		ret = pcibios_err_to_errno(ret);

		return ret;
	}

	/* 64 bit address, using next bar */
	if (bar_addr_l & PCI_BASE_ADDRESS_MEM_TYPE_64) {
		where += 4;
		ret = pci_read_config_dword(pci_dev, where, &bar_addr_h);
		if (ret) {
			dev_err(dev, "Unable to read SR-IOV extension BAR%d\n",
				bar_nr);
			ret = pcibios_err_to_errno(ret);

			return ret;
		}
	}

	bar_addr_l &= PCI_BASE_ADDRESS_MEM_MASK;
	bar_mask = (bar_inf[bar_nr].size - 1);

	*bar_vf_off = bar_mask & (((u64)bar_addr_h << 32) | (u64)bar_addr_l);

	dev_dbg(dev, "First VF offset on BAR%d is %#llx\n", bar_nr, *bar_vf_off);

	return 0;
}
EXPORT_SYMBOL_GPL(mv_get_bar_vf_off);


int mv_facility_conf_init(struct device *dev)
{
	struct pci_dev		*pci_dev;
	void __iomem		*vaddr;
	phys_addr_t		paddr;
	void			*barmap_addr;
	struct npu_bar_map	*barmap;
	int			ret, bar, offset;
	unsigned long		bar_size;

	if (!dev) {
		dev_err(dev, "invalid configuration information\n");
		return -EFAULT;
	}

	if (fclts_conf) {
		dev_err(dev, "mv_conf_init called once\n");
		return 0;
	}

	fclts_conf = kzalloc(sizeof(*fclts_conf), GFP_KERNEL);
	if (!fclts_conf) {
		dev_err(dev, "failed to alloc mem\n");
		return -ENOMEM;
	}

	pci_dev = to_pci_dev(dev);

	/* Request all memory BARs */
	fclts_conf->bars_mask = pci_select_bars(pci_dev, IORESOURCE_MEM);
	dev_info(dev, "PCI memory bars are %#x\n", fclts_conf->bars_mask);

	ret = pci_request_selected_regions(pci_dev, fclts_conf->bars_mask,
					   "host-facility");
	if (ret) {
		dev_err(dev, "Failed to request Facility memory BARs\n");
		goto mem_release;
	}

	/* Map Facility area BAR0 from BAR start, used for memory sharing
	 * between host and target by user-space applications
	 */
	bar = 0;
	bar_size = NPU_BARMAP_BAR0_TOTAL_SIZE;
	offset = 0;
	dev_dbg(dev, "Mapping BAR%d size 0x%lx offset 0x%x\n",
		bar, bar_size, offset);

	vaddr = pci_iomap_range(pci_dev, bar, offset, 0);
	if (!vaddr) {
		dev_err(dev, "Facility map shmem %lx@%#x on bar%i failed\n",
			bar_size, offset, bar);
		ret = PTR_ERR(vaddr);
		goto regions_release;
	}
	paddr = pci_resource_start(pci_dev, bar);

	fclts_conf->shmem_bar[SHM_BAR0].size = bar_size;
	fclts_conf->shmem_bar[SHM_BAR0].vaddr = vaddr;
	fclts_conf->shmem_bar[SHM_BAR0].paddr = paddr;

	dev_info(dev, "BAR%d virt %pK phys %#llx size 0x%lx\n", bar,
		fclts_conf->shmem_bar[SHM_BAR0].vaddr,
		fclts_conf->shmem_bar[SHM_BAR0].paddr,
		bar_size);

	/* Map Facility area BAR2 from BAR end before pci-bootcmd area,
	 * used for memory sharing between host and target by kernel-space
	 * applications
	 */
	bar = 2;
	bar_size = NPU_BARMAP_BAR2_TOTAL_SIZE;
	offset = pci_resource_len(pci_dev, bar) -
		(NPU_BARMAP_PCI_BOOTCMD_SIZE + bar_size);
	dev_dbg(dev, "Mapping BAR%d size 0x%lx offset 0x%x\n",
		bar, bar_size, offset);

	vaddr = pci_iomap_range(pci_dev, bar, offset, bar_size);
	if (!vaddr) {
		dev_err(dev, "Facility map shmem %lx@%#x on bar%i failed\n",
			bar_size, offset, bar);
		ret = PTR_ERR(vaddr);
		goto iomap_release;
	}

	paddr = pci_resource_start(pci_dev, bar) + offset;

	fclts_conf->shmem_bar[SHM_BAR2].size = bar_size;
	fclts_conf->shmem_bar[SHM_BAR2].vaddr = vaddr;
	fclts_conf->shmem_bar[SHM_BAR2].paddr = paddr;

	dev_info(dev, "BAR%d virt %pK phys %#llx size 0x%lx\n", bar,
		fclts_conf->shmem_bar[SHM_BAR2].vaddr,
		fclts_conf->shmem_bar[SHM_BAR2].paddr,
		bar_size);

	/* Map all BAR4 area for Facilities, area maps to AP register space
	 * and is used for msi doorbells
	 */
	bar = 4;
	bar_size = pci_resource_len(pci_dev, bar);
	offset = 0;
	dev_dbg(dev, "Mapping BAR%d size 0x%lx offset 0x%x\n",
		bar, bar_size, offset);

	vaddr = pci_iomap_range(pci_dev, bar, offset, 0);
	if (!vaddr) {
		dev_err(dev, "Facility map trgt reg %lx@%#x on bar%i failed\n",
			bar_size, offset, bar);
		ret = PTR_ERR(vaddr);
		goto iomap_release;
	}

	paddr = pci_resource_start(pci_dev, bar);

	fclts_conf->trg_reg_bar.size = bar_size;
	fclts_conf->trg_reg_bar.vaddr = vaddr;
	fclts_conf->trg_reg_bar.paddr = paddr;

	dev_info(dev, "BAR%d virt %pK phys %#llx size 0x%lx\n", bar,
		fclts_conf->trg_reg_bar.vaddr,
		fclts_conf->trg_reg_bar.paddr,
		bar_size);

	/* Limit DMA buffers to lower 64GB of memory.
	 * 64GB limitation is due PCIe ATU window size limitation.
	 * ATU has 16 window's, window size is 4GB.
	 */
	ret = dma_set_mask_and_coherent(dev, DMA_BIT_MASK(36));
	if (ret) {
		dev_err(dev, "cannot set dma_mask\n");
		goto iomap_release;
	}

	/* barmap is @ end of BAR2 shmem_bar address */
	barmap_addr = (void*)((u64)fclts_conf->shmem_bar[SHM_BAR2].vaddr +
				NPU_BARMAP_BAR2_FACILITIES_SIZE);

	barmap = (struct npu_bar_map*)barmap_addr;

	/* wait for NPU to finish barmap configuration */
	while (readl(&barmap->cookie) != NPU_BARMAP_COOKIE) {
		dev_info_once(dev, "NPU barmap not configured, waiting...");
		usleep_range(500, 1000);
	}

	dev_info(dev, "found barmap version 0x%x\n", barmap->version);

	/* check barmap version */
	if (barmap->version != NPU_BARMAP_VERSION) {
		dev_err(dev,
			"NPU barmap version mismatch got 0x%x, want 0x%x\n",
			barmap->version, NPU_BARMAP_VERSION);
		ret = -EFAULT;
		goto iomap_release;
	}

	fclts_conf->barmap_addr = barmap_addr;
	fclts_conf->dev = dev;

	/* initialize facilities based on configuration */
	ret = facility_facilities_init(fclts_conf);
	if (ret) {
		dev_err(dev, "facilities init failed %d\n", ret);
		goto iomap_release;
	}

	/* set the control facility barmap */
	fclts_conf->ctrl_map =
		fclts_conf->fclts[MV_FACILITY_CONTROL].memmap.vaddr;

	if (!(fclts_conf->ctrl_map->cookie == ARMADA_FACILITY_COOKIE)) {
		dev_err(dev, "target cookie is missing\n");
		ret = -EFAULT;
		goto facilities_release;
	}

	dev_info(dev, "Target cookie found, waiting for handshake\n");
	/* wait for target to finish configuration */
	while(!(fclts_conf->ctrl_map->handshake & CTRL_FCLT_TRGT_INIT))
		;

	dev_info(dev, "Target init done, continue...\n");
	ret = facility_t2h_dbell_init(fclts_conf);
	if (ret) {
		dev_err(dev, "facility_t2h_dbell_init failed %d\n", ret);
		goto facilities_release;
	}

	ret = facility_h2t_dbell_init(fclts_conf);
	if (ret) {
		dev_err(dev, "facility_h2t_dbell_init failed %d\n", ret);
		goto t2h_dbell_release;
	}

	ret = facility_sysfs_init(fclts_conf);
	if (ret) {
		dev_err(dev, "facility sysfs init failed %d\n", ret);
		goto h2t_dbell_release;
	}

	print_hex_dump_debug("npu_barmap", DUMP_PREFIX_OFFSET, 16, 1,
			(void *)barmap_addr, sizeof(npu_barmap), false);

	print_hex_dump_debug("facilities", DUMP_PREFIX_OFFSET, 16, 1,
			(void *)facilities, sizeof(facilities), true);

	fclts_conf->ctrl_map->handshake |= CTRL_FCLT_HOST_INIT;
	fclts_conf->conf_done = true;

	INIT_DELAYED_WORK(&fclts_conf->fclt_work, facility_h2t_dbell_worker);
	schedule_delayed_work(&fclts_conf->fclt_work, HZ);

	return 0;

h2t_dbell_release:
	facility_h2t_dbell_release(fclts_conf);

t2h_dbell_release:
	facility_t2h_dbell_release(fclts_conf);

facilities_release:
	facility_facilities_release(fclts_conf);

iomap_release:
	if (fclts_conf->trg_reg_bar.vaddr)
		iounmap((void *)fclts_conf->trg_reg_bar.vaddr);

	if (fclts_conf->shmem_bar[SHM_BAR0].vaddr)
		iounmap((void *)fclts_conf->shmem_bar[SHM_BAR0].vaddr);

	if (fclts_conf->shmem_bar[SHM_BAR2].vaddr)
		iounmap((void *)fclts_conf->shmem_bar[SHM_BAR2].vaddr);

regions_release:
	pci_release_selected_regions(pci_dev, fclts_conf->bars_mask);

mem_release:
	kfree(fclts_conf);
	fclts_conf = NULL;

	return ret;


}
EXPORT_SYMBOL_GPL(mv_facility_conf_init);


void mv_facility_conf_release(void)
{
	if (!fclts_conf) {
		pr_info("Facility not initialized\n");
		return;
	}

	cancel_delayed_work_sync(&fclts_conf->fclt_work);

	facility_sysfs_release();
	facility_h2t_dbell_release(fclts_conf);
	facility_t2h_dbell_release(fclts_conf);
	facility_facilities_release(fclts_conf);
	iounmap((void *)fclts_conf->trg_reg_bar.vaddr);
	iounmap((void *)fclts_conf->shmem_bar[SHM_BAR0].vaddr);
	iounmap((void *)fclts_conf->shmem_bar[SHM_BAR2].vaddr);
	pci_release_selected_regions(to_pci_dev(fclts_conf->dev),
				     fclts_conf->bars_mask);

	dev_info(fclts_conf->dev, "Facility released");

	kfree(fclts_conf);
	fclts_conf = NULL;
}
EXPORT_SYMBOL_GPL(mv_facility_conf_release);

void mv_facility_host_is_alive(int handle)
{
	struct fclt		*fclt;
	struct fclts_conf	*fclts_cnf;

	if (!facility_conf_done())
		return;

	fclt = facility_get(handle);
	if (IS_ERR(fclt))
		return;

	fclts_cnf = fclt->fclts_cnf;
	fclts_conf->ctrl_map->handshake |= CTRL_FCLT_HOST_ALIVE;
}
EXPORT_SYMBOL_GPL(mv_facility_host_is_alive);

int mv_get_facility_instance_count(char *name)
{
	/* For now return the instance count for any name */
	return MAX_ARMADA_FACILITY_INSTANCES;
};
EXPORT_SYMBOL_GPL(mv_get_facility_instance_count);

int mv_get_facility_handle(char *name)
{
	struct device		*dev;
	int			fcl;

	if (!facility_conf_done())
		return -EAGAIN;

	dev = fclts_conf->dev;

	for (fcl = 0; fcl < fclts_conf->fclts_nr; fcl++) {
		if (!strcmp(fclts_conf->fclts[fcl].name, name))
			break;
	}

	if (fcl == fclts_conf->fclts_nr) {
		dev_err(dev, "facility %s not found\n", name);
		return -ENOENT;
	}

	return fcl;
}
EXPORT_SYMBOL_GPL(mv_get_facility_handle);

int mv_get_multi_facility_handle(int instance, char *name)
{
	if (instance >= MAX_ARMADA_FACILITY_INSTANCES)
		return -ENOENT;

	/* Single instance supported */
	return mv_get_facility_handle(name);
}
EXPORT_SYMBOL_GPL(mv_get_multi_facility_handle);

int mv_pci_get_dma_dev(int handle, int index, struct device **dev)
{
	struct fclt	*fclt;

	(void) index;

	if (!facility_conf_done())
		return -EAGAIN;

	fclt = facility_get(handle);
	if (IS_ERR(fclt))
		return PTR_ERR(fclt);

	if (!fclt->dma_dev)
		return -ENODEV;

	*dev = fclt->dma_dev;

	return 0;
}
EXPORT_SYMBOL_GPL(mv_pci_get_dma_dev);


int mv_get_num_dbell(int handle, enum mv_target target, uint32_t *num_dbells)
{
	struct fclt	*fclt;

	if (!facility_conf_done())
		return -EAGAIN;

	fclt = facility_get(handle);
	if (IS_ERR(fclt))
		return PTR_ERR(fclt);

	if (target == MV_TARGET_HOST) {
		*num_dbells = fclt->dbells.t2h_nr;
		return 0;
	}

	if (target == MV_TARGET_EP) {
		*num_dbells = fclt->dbells.h2t_nr;
		return 0;
	}

	return -EINVAL;
}
EXPORT_SYMBOL_GPL(mv_get_num_dbell);


int mv_request_dbell_irq(int handle, uint32_t dbell,
			 irq_handler_t handler, void *arg,
			 const struct cpumask *cpumask)
{
	struct fclt		*fclt;
	struct fclts_conf	*fclts_cnf;
	struct t2h_data		*t2h_data;
	int			ret;

	t2h_data = facility_t2h_dbell_get(handle, dbell);
	if (IS_ERR(t2h_data))
		return PTR_ERR(t2h_data);

	fclt = facility_get(handle);
	fclts_cnf = fclt->fclts_cnf;

	ret = request_irq(t2h_data->irq, handler, 0, t2h_data->name, arg);
	if (ret)
		dev_err(fclts_cnf->dev,
			"request dbell irq facility %s dbell %d err %d\n",
			fclt->name, dbell, ret);
	else {
		if (cpumask)
			irq_set_affinity_hint(t2h_data->irq, cpumask);

		disable_irq(t2h_data->irq);
		dev_info(fclts_cnf->dev, "%s request_irq = %d\n",
			t2h_data->name, t2h_data->irq);
	}

	return ret;
}
EXPORT_SYMBOL_GPL(mv_request_dbell_irq);


int mv_dbell_enable(int handle, uint32_t dbell)
{
	struct t2h_data		*t2h_data;

	t2h_data = facility_t2h_dbell_get(handle, dbell);
	if (IS_ERR(t2h_data))
		return PTR_ERR(t2h_data);

	enable_irq(t2h_data->irq);

	return 0;
}
EXPORT_SYMBOL_GPL(mv_dbell_enable);


int mv_dbell_disable(int handle, uint32_t dbell)
{
	struct t2h_data		*t2h_data;

	t2h_data = facility_t2h_dbell_get(handle, dbell);
	if (IS_ERR(t2h_data))
		return PTR_ERR(t2h_data);

	disable_irq(t2h_data->irq);

	return 0;
}
EXPORT_SYMBOL_GPL(mv_dbell_disable);


int mv_dbell_disable_nosync(int handle, uint32_t dbell)
{
	struct t2h_data		*t2h_data;

	t2h_data = facility_t2h_dbell_get(handle, dbell);
	if (IS_ERR(t2h_data))
		return PTR_ERR(t2h_data);

	disable_irq_nosync(t2h_data->irq);

	return 0;
}
EXPORT_SYMBOL_GPL(mv_dbell_disable_nosync);


int mv_free_dbell_irq(int handle, uint32_t dbell, void *arg)
{
	struct fclt		*fclt;
	struct fclts_conf	*fclts_cnf;
	struct t2h_data		*t2h_data;

	t2h_data = facility_t2h_dbell_get(handle, dbell);
	if (IS_ERR(t2h_data))
		return PTR_ERR(t2h_data);

	fclt = facility_get(handle);
	fclts_cnf = fclt->fclts_cnf;

	free_irq(t2h_data->irq, arg);
	dev_info(fclts_cnf->dev, "free_irq = %d\n", t2h_data->irq);

	return 0;
}
EXPORT_SYMBOL_GPL(mv_free_dbell_irq);


int mv_send_dbell(int handle, uint32_t dbell)
{
	struct fclts_conf	*fclts_cnf;
	struct fclt		*fclt;

	if (!facility_conf_done())
		return -EAGAIN;

	fclt = facility_get(handle);
	if (IS_ERR(fclt))
		return PTR_ERR(fclt);

	fclts_cnf = fclt->fclts_cnf;

	if (dbell >= fclt->dbells.h2t_nr) {
		dev_err(fclts_cnf->dev, "facility %s dbell %d invalid\n",
			fclt->name, dbell);
		return -EINVAL;
	}

	dev_dbg(fclts_cnf->dev,
		"invoked for facility %s, dbell-%d\n", fclt->name, dbell);

	if (!fclt->dbells.h2t_msg[dbell].address) {
		dev_err(fclts_cnf->dev, "facility %s dbell %d is not set\n",
			fclt->name, dbell);
		return -EAGAIN;
	}

	writel(fclt->dbells.h2t_msg[dbell].data,
		(void*)fclt->dbells.h2t_msg[dbell].address);

	return 0;
}
EXPORT_SYMBOL_GPL(mv_send_dbell);

int mv_get_msi_id(int handle, uint32_t dbell, uint32_t *msi_id)
{
	struct fclts_conf	*fclts_cnf;
	struct fclt	*fclt;

	if (!msi_id)
		return -EINVAL;

	if (!facility_conf_done())
		return -EAGAIN;

	fclt = facility_get(handle);
	if (IS_ERR(fclt))
		return PTR_ERR(fclt);

	fclts_cnf = fclt->fclts_cnf;

	if (dbell >= fclt->dbells.t2h_nr) {
		dev_err(fclts_cnf->dev, "facility %s dbell %d invalid\n",
			fclt->name, dbell);
		return -EINVAL;
	}

	if (!fclt->dbells.t2h_data[dbell].irq) {
		dev_err(fclts_cnf->dev, "facility %s dbell %d is not set\n",
			fclt->name, dbell);
		return -EAGAIN;
	}

	*msi_id = fclt->dbells.t2h_data[dbell].msix_id;

	return 0;
}
EXPORT_SYMBOL_GPL(mv_get_msi_id);

int mv_get_bar_mem_map(int handle, mv_bar_map_t *bar_map)
{
	struct fclt	*fclt;

	if (!facility_conf_done())
		return -EAGAIN;

	fclt = facility_get(handle);
	if (IS_ERR(fclt))
		return PTR_ERR(fclt);

	bar_map->addr.host_addr = fclt->memmap.vaddr;
	bar_map->memsize = fclt->memmap.size;

	return 0;
}
EXPORT_SYMBOL_GPL(mv_get_bar_mem_map);


/* this is a MRVL internal routine */
int mv_get_host_mapped_mem_base(u64 *host_virt_addr, size_t *host_mem_size)
{
	/* stub routine, to be deprecated from Host */
	pr_err("API not supported on Host\n");
	return -ENOSYS;
}
EXPORT_SYMBOL_GPL(mv_get_host_mapped_mem_base);
