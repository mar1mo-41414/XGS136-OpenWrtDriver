// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) (2020) Marvell. */

#include <linux/armada-pcie-ep.h>
#include <linux/device.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/kobject.h>
#include <linux/module.h>
#include <linux/msi.h>
#include <linux/pci_regs.h>
#include <linux/printk.h>
#include <linux/slab.h>
#include <linux/sysfs.h>

#include "mv_facility.h"
#include "barmap.h"
#include "facility_conf.h"
#include "facility_target.h"
#include "facility_dma_copy.h"

extern void __iomem	*bar0_addr;
extern size_t		bar0_size;
extern void __iomem	*bar2_addr;
extern size_t		bar2_size;

#define ARMADA_HOST_BASE	(1ull << 39)
#define ARMADA_HOST_SIZE	(1ull << 36)
#define DMA_H2T_BYTE_THRSH	(8)
#define DMA_T2H_BYTE_THRSH	(32)

#define MSIX_DWORD0(ind)	(ind * PCI_MSIX_ENTRY_SIZE + PCI_MSIX_ENTRY_LOWER_ADDR)
#define MSIX_DWORD1(ind)	(ind * PCI_MSIX_ENTRY_SIZE + PCI_MSIX_ENTRY_UPPER_ADDR)
#define MSIX_DWORD2(ind)	(ind * PCI_MSIX_ENTRY_SIZE + PCI_MSIX_ENTRY_DATA)
#define MSIX_DWORD3(ind)	(ind * PCI_MSIX_ENTRY_SIZE + PCI_MSIX_ENTRY_VECTOR_CTRL)

struct h2t_data {
	unsigned int		irq;		/* irq number		*/
	unsigned short		msi_idx;	/* dbell msi index	*/
	char			name[DBELL_FULL_NAME_LEN];
};

struct fclt_dbell {
	unsigned int		h2t_nr;		/* h2t dbell number	*/
	struct h2t_data		*h2t_data;	/* h2t per msi idx db	*/

	unsigned int		t2h_nr;		/* t2h dbell number	*/
	struct dbell_msg	*t2h_msg;	/* t2h dbell msi_msg	*/
};

/* dma structures */
struct dma_eng {
	void			*dma_hndl;	/* dma eng handle	*/
	enum mv_dma_dir		dir;		/* eng direction	*/
	spinlock_t		lock;		/* dma eng access lock	*/
};

struct dma_engs {
	int			dma_nr;		/* # of DMA engs	*/
	struct dma_eng		dma_eng[FCLT_MAX_DMA];	/* engine array	*/
};

struct bar_addr {
	void __iomem		*vaddr;		/* virtual address	*/
	unsigned long		size;		/* bar size		*/
};

struct host_map {
	void __iomem		*vaddr;		/* Host virtual addr	*/
	phys_addr_t		paddr;		/* Host physical addr	*/
	unsigned long		size;		/* Host map size	*/
};

/* facility data structure */
struct fclt {
	struct device		*dma_dev;	/* facility dma device	*/
	char			name[FACILITY_NAME_LEN + 1];
	uint64_t		flags;
	struct bar_addr		memmap;		/* facility bar map	*/
	struct fclts_conf	*fclts_cnf;	/* fclts manager ptr	*/
	struct fclt_dbell	dbells;		/* h2t/t2h dbells	*/
	struct dma_engs		*dma_engs;	/* dma engine array	*/
};

/* facilities manager data structure */
struct fclts_conf {
	struct device		*dev;		/* dev bound to fclts	*/
	struct bar_addr		shmem_bar[SHM_BAR_MAX];/* shared mem bar*/
	void 			*barmap_addr;	/* BAR2 barmap addr	*/
	struct host_map		host_map;	/* host mapping addr	*/
	struct ctrl_map		*ctrl_map;	/* control facility map	*/
	struct delayed_work	fclt_work;	/* facility work	*/
	bool			conf_done;	/* facility config done	*/
	unsigned int		fclts_nr;	/* # of facilities	*/
	struct fclt		*fclts;		/* facilities array	*/
	unsigned int		h2t_dbell_set_nr;/* h2t msi set number	*/
};


struct fclts_conf	*fclts_conf;		/* facilities manage db */
static struct kobject	*fclt_kobject;		/* sysfs kernel object	*/
static char *dma_dir[] = {"to host", "from host"};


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
	struct h2t_data		*dbell_data;
	int			fcl, dbell, off = 0;

	barmap = (struct npu_bar_map *)fclts_conf->barmap_addr;

	off += sprintf(buf + off, "Compile time configuration\n");
	off += sprintf(buf + off, "~~~~~~~~~~~~~~~~~~~~~~~~~~\n");

	off += sprintf(buf + off, "Barmap Version: major=%d minor=%d\n",
			barmap->version >> 16, barmap->version & 0xffff);

	off += sprintf(buf + off, "barmap (count %ld)\n",
			ARRAY_SIZE(barmap->facility_map));

	for (fcl = 0; fcl < ARRAY_SIZE(barmap->facility_map); fcl++) {
		struct facility_bar_map	*fclt_map;

		fclt_map = &barmap->facility_map[fcl];
		off += sprintf(buf + off,
			"%d) type %d BAR%d map [offset=%6x, size=%6x]\n",
			fcl,
			fclt_map->type,
			(fclt_map->bar == SHM_BAR0) ? 0 : 2,
			fclt_map->offset,
			fclt_map->size);
	}

	off += sprintf(buf + off, "facilities (count %ld)\n",
			ARRAY_SIZE(facilities));

	for (fcl = 0; fcl < ARRAY_SIZE(facilities); fcl++) {
		off += sprintf(buf + off,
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

	off += sprintf(buf + off, "\nRun time configuration\n");
	off += sprintf(buf + off, "~~~~~~~~~~~~~~~~~~~~~~\n");

	ctrl_map = fclts_conf->ctrl_map;

	off += sprintf(buf + off,
			"bar0 [virt %pK phys %#llx size 0x%lx]\n",
			fclts_conf->shmem_bar[SHM_BAR0].vaddr,
			virt_to_phys(fclts_conf->shmem_bar[SHM_BAR0].vaddr),
			fclts_conf->shmem_bar[SHM_BAR0].size);

	off += sprintf(buf + off,
			"bar2 [virt %pK size 0x%lx]\n",
			fclts_conf->shmem_bar[SHM_BAR2].vaddr,
			fclts_conf->shmem_bar[SHM_BAR2].size);

	off += sprintf(buf + off,
			"host mem map [virt %pK phys %#llx size 0x%lx]\n",
			fclts_conf->host_map.vaddr,
			fclts_conf->host_map.paddr,
			fclts_conf->host_map.size);

	off += sprintf(buf + off,
			"barmap virt %pK\n",
			fclts_conf->barmap_addr);

	off += sprintf(buf + off,
			"facilities count %d handshake 0x%x conf_done %s\n",
			fclts_conf->fclts_nr,
			ctrl_map->handshake,
			(fclts_conf->conf_done) ? "yes" : "no");

	/* traverse all facilities */
	for (fcl = 0; fcl < fclts_conf->fclts_nr; fcl++) {
		fclt = &fclts_conf->fclts[fcl];

		off += sprintf(buf + off,
				"%d) %-15s\n================\n",
				fcl, fclt->name);

		off += sprintf(buf + off,
			"   memmap virt: %pK phys: %llx size 0x%lx\n",
			fclt->memmap.vaddr,
			virt_to_phys(fclt->memmap.vaddr),
			fclt->memmap.size);

		if (fclt->dbells.h2t_nr) {
			off += sprintf(buf + off,
				       "   h2t dbell count %d\n",
				       fclt->dbells.h2t_nr);

			for (dbell = 0; dbell < fclt->dbells.h2t_nr; dbell++) {
				dbell_data = &fclt->dbells.h2t_data[dbell];

				off += sprintf(buf + off,
						"\t%d) %s irq# %d msi_idx %d\n",
						dbell,
						dbell_data->name,
						dbell_data->irq,
						dbell_data->msi_idx);
			}
		}

		if (fclt->dbells.t2h_nr) {
			off += sprintf(buf + off,
					"   t2h dbell count %d\n",
					fclt->dbells.t2h_nr);

			for (dbell = 0; dbell < fclt->dbells.t2h_nr; dbell++) {
				dbell_msg = &fclt->dbells.t2h_msg[dbell];

				off += sprintf(buf + off,
						"\t%d) msi addr %llx data %x\n",
						dbell,
						dbell_msg->address,
						dbell_msg->data);
			}
		}

		if (fclt->dma_engs) {
			off += sprintf(buf + off, "   number of dma: %d\n",
					fclt->dma_engs->dma_nr);
		}
	}

	off += sprintf(buf + off,
			"\nbarmap h2t dbells\n=================\n");

	for (dbell = 0; dbell < ctrl_map->h2t_dbell_cnt; dbell++) {
		dbell_msg = &ctrl_map->h2t_dbell_msg[dbell];

		off += sprintf(buf + off,
				"  %d) addr %llx data %x\n",
				dbell,
				dbell_msg->address,
				dbell_msg->data);
	}

	off += sprintf(buf + off, "\nh2t dbell set # %d\n",
			fclts_conf->h2t_dbell_set_nr);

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
	u64			trgt_addr;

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
		trgt_addr = (u64)fclts_cnf->shmem_bar[fclt_map->bar].vaddr +
				fclt_map->offset;
		fclt->memmap.vaddr = (void*)trgt_addr;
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
	struct fclt_dbell	*fclt_dbell;
	int			fcl, alloc_size, dbell_nr;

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
		alloc_size = dbell_nr * sizeof(*fclt_dbell->t2h_msg);
		fclt_dbell->t2h_msg = kzalloc(alloc_size, GFP_KERNEL);
		if (!fclt_dbell->t2h_msg)
			return -ENOMEM;
	}

	return 0;
}

static void facility_t2h_dbell_release(struct fclts_conf *fclts_cnf)
{
	struct fclt_dbell	*fclt_dbell;
	int			fcl;

	for (fcl = 0; fcl < fclts_cnf->fclts_nr; fcl++) {
		fclt_dbell = &fclts_cnf->fclts[fcl].dbells;

		kfree(fclt_dbell->t2h_msg);
	}
}

static void facility_t2h_dbell_worker(struct work_struct *work)
{
	struct fclts_conf	*fclts_cnf;
	struct fclt		*fclt;
	struct dbell_msg	*t2h_msg;
	void __iomem		*msix_table;
	int			fcl, dbell, dbell_nr,
				dbell_miss_nr = 0, vec_id = 0;
	u64			address;

	fclts_cnf = container_of(work, struct fclts_conf, fclt_work.work);

	if (!(fclts_cnf->ctrl_map->handshake & CTRL_FCLT_HOST_INIT)) {
		dev_dbg(fclts_cnf->dev,
			"waiting for host control hshake:0x%x\n",
			fclts_cnf->ctrl_map->handshake);
		schedule_delayed_work(&fclts_cnf->fclt_work, HZ);

		return;
	}

	msix_table = fclts_conf->shmem_bar[SHM_BAR0].vaddr + NPU_BARMAP_MSIX_TABLE_OFFSET;

	/* allocate per facility */
	for (fcl = 0; fcl < fclts_cnf->fclts_nr; fcl++) {
		fclt = &fclts_cnf->fclts[fcl];

		dbell_nr = fclt->dbells.t2h_nr;

		for (dbell = 0; dbell < dbell_nr; dbell++, vec_id++) {
			t2h_msg = &fclt->dbells.t2h_msg[dbell];

			if (t2h_msg->address) {
				/* dbell already set */
				continue;
			}

			address = readl(msix_table + MSIX_DWORD1(vec_id));
			address = address << 32;
			address |= readl(msix_table + MSIX_DWORD0(vec_id));

			if (!address) {
				dev_err(fclts_cnf->dev,
					"failed to get msi_msg fcl %d dbell %d vec_id %d\n",
					fcl, dbell, vec_id);
				dbell_miss_nr++;
				continue;
			}

			address += (u64)fclts_cnf->host_map.vaddr;

			t2h_msg->data = readl(msix_table +  MSIX_DWORD2(vec_id));
			t2h_msg->address = address;
		}
	}

	/* we wait for all host irq requests */
	/* FIXME: add some deadline for this worker, should not run forever */
	if (dbell_miss_nr) {
		dev_err(fclts_cnf->dev,
			"waiting for t2h dbell, missing %d total dbells %d\n",
			dbell_miss_nr, vec_id);
		schedule_delayed_work(&fclts_cnf->fclt_work, HZ);

		return;
	}

	/* all t2h dbells set */
	dev_info(fclts_cnf->dev,
		"facility finished setting all %d Target => Host doorbells\n",
		vec_id);
}

static int facility_h2t_dbell_count_get(struct fclts_conf *fclts_cnf)
{
	struct fclt		*fclt;
	int			fcl, dbell_nr = 0;

	for (fcl = 0; fcl < fclts_conf->fclts_nr; fcl++) {
		fclt = &fclts_conf->fclts[fcl];

		dbell_nr += fclt->dbells.h2t_nr;
	}

	return dbell_nr;
}

/* platform_msi_domain_alloc_irqs callback */
static void facility_h2t_dbell_set_msi(struct msi_desc *desc, struct msi_msg *msg)
{
	int			fcl, dbell, dbell_idx = 0, dbell_nr;
	u16			msi_index = desc->platform.msi_index;
	struct fclt		*fclt;
	struct dbell_msg	*dbell_msg;
	struct h2t_data		*h2t_data;
	struct ctrl_map		*ctrl_map;
	bool			msi_index_found = false;

	/* TODO: add support for pci_get_drvdata() instead of global use */
	dev_err(fclts_conf->dev, "msi_index %d dbell:0x%x/%x 0x%x\n",
		msi_index, msg->address_hi, msg->address_lo, msg->data);

	/* search for the msi_index in the facility table */
	for (fcl = 0; fcl < fclts_conf->fclts_nr; fcl++) {
		fclt = &fclts_conf->fclts[fcl];

		for (dbell = 0; dbell < fclt->dbells.h2t_nr; dbell++) {
			h2t_data = &fclt->dbells.h2t_data[dbell];

			if (h2t_data->msi_idx == msi_index) {
				msi_index_found = true;
				goto found_msi_idx;
			}
			dbell_idx++;
		}
	}

found_msi_idx:
	if (!msi_index_found) {
		dev_err(fclts_conf->dev,
			"failed to find msi_index %d dbell:%#x/%#x %#x\n",
			desc->platform.msi_index, msg->address_hi,
			msg->address_lo, msg->data);
		return;
	}

	dev_err(fclts_conf->dev, "msi_index %d found fcl %d dbell %d\n",
		msi_index, fcl, dbell);

	ctrl_map = fclts_conf->ctrl_map;
	dbell_msg = &ctrl_map->h2t_dbell_msg[msi_index];

	/* update the Control Facility h2t dbell */
	dbell_msg->address = ((u64)msg->address_hi) << 32;
	dbell_msg->address |= msg->address_lo & ARMADA_AP_REG_MASK;
	dbell_msg->data = msg->data;

	dev_err(fclts_conf->dev,
		"dbell h2t updated msi_index %d dbell:%#x/%#x %#x\n",
		msi_index, msg->address_hi,
		msg->address_lo, msg->data);

	/* update the number of dbell msi set for all facilities */
	fclts_conf->h2t_dbell_set_nr++;

	dbell_nr = facility_h2t_dbell_count_get(fclts_conf);

	/* give indication when last h2t dbell is ready */
	if (fclts_conf->h2t_dbell_set_nr == dbell_nr) {
		dev_info(fclts_conf->dev,"got last h2t dbell msi\n");
	} else
		dev_dbg(fclts_conf->dev,"got h2t dbell msi %d, need %d\n",
			fclts_conf->h2t_dbell_set_nr, dbell_nr);

	/* signal host that first h2t dbell was set */
	ctrl_map->handshake |= CTRL_FCLT_TRGT_H2T_DBELL;
	wmb();
}

static int facility_h2t_dbell_init(struct fclts_conf *fclts_cnf)
{
	struct device		*dev;
	struct msi_desc		*desc;
	struct ctrl_map		*ctrl_map;
	struct fclt_dbell	*fclt_dbell;
	int			fcl, dbell;
	int			ret, alloc_size, dbell_nr, dbell_remain;

	ctrl_map = fclts_cnf->ctrl_map;
	dev = fclts_cnf->dev;

	ctrl_map->h2t_dbell_cnt = 0;

	/* clear the total h2t dbell msi set number */
	fclts_cnf->h2t_dbell_set_nr = 0;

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
		alloc_size = dbell_nr * sizeof(*fclt_dbell->h2t_data);
		fclt_dbell->h2t_data = kzalloc(alloc_size, GFP_KERNEL);
		if (!fclt_dbell->h2t_data)
			return -ENOMEM;

		/* create the dbell name based on facility name and dbell # */
		for (dbell = 0; dbell < dbell_nr; dbell++) {
			sprintf(fclt_dbell->h2t_data[dbell].name,
				"%.*s-db%d", DBELL_NAME_LEN,
				fclts_cnf->fclts[fcl].name, dbell);
			fclt_dbell->h2t_data[dbell].msi_idx = INVALID_INDEX;
		}

		ctrl_map->h2t_dbell_cnt += dbell_nr;
	}

	if (!ctrl_map->h2t_dbell_cnt) {
		dev_info(dev, "Facility has no h2t dbells\n");
		return 0;
	}

	/* Allocate platform MSIs */
	ret = platform_msi_domain_alloc_irqs(dev, ctrl_map->h2t_dbell_cnt,
					     facility_h2t_dbell_set_msi);
	if (ret) {
		dev_err(dev, "failed to alloc irqs for %d dbells\n",
			ctrl_map->h2t_dbell_cnt);
		return ret;
	}

	fcl = 0;
	dbell_nr = 0;
	dbell_remain = 0;

	/* Save allocated IRQ numbers for each msi index */
	for_each_msi_entry(desc, dev) {
		if (dbell_remain == 0) {
			dbell = 0;

			/* find next facility that has dbells */
			for (; fcl < fclts_cnf->fclts_nr; fcl++) {
				fclt_dbell = &fclts_cnf->fclts[fcl].dbells;

				if (fclt_dbell->h2t_nr) {
					dbell_remain = fclt_dbell->h2t_nr;
					break;
				}
			}
		}

		/* no more dbells to handle */
		if (dbell_remain == 0)
			break;

		/* this should never happen, number of msi larger than
		 * h2t dbell count of all facilities
		 */
		if (desc->platform.msi_index >= ctrl_map->h2t_dbell_cnt) {
			dev_err(dev,
				"fcl %d h2t dbell %d msi_index %d too large\n",
				fcl, dbell, desc->platform.msi_index);
			ret = -EFAULT;
			goto free_irqs;
		}

		/* save the msi_index & irq */
		fclt_dbell->h2t_data[dbell].msi_idx = desc->platform.msi_index;
		fclt_dbell->h2t_data[dbell].irq = desc->irq;

		dev_dbg(dev,
			"fcl %d dbell %d msi_index %d irq: %d dbell_remain %d\n",
			fcl, dbell, desc->platform.msi_index, desc->irq,
			dbell_remain);

		dbell++;
		dbell_nr++;
		dbell_remain--;

		/* no more dbells on this facility, go to next facility */
		if (dbell_remain == 0)
			fcl++;
	}

	/* check that all h2t dbell were assigned */
	if (dbell_nr != ctrl_map->h2t_dbell_cnt) {
		dev_err(dev,
			"irq assignment mismatch msi_index %d h2t_dbells %d\n",
			dbell_nr, ctrl_map->h2t_dbell_cnt);

		ret = -EFAULT;
		goto free_irqs;

	}

	return 0;

free_irqs:
	platform_msi_domain_free_irqs(dev);

	return ret;

}

static void facility_h2t_dbell_release(struct fclts_conf *fclts_cnf)
{
	struct fclt_dbell	*fclt_dbell;
	int			fcl;

	for (fcl = 0; fcl < fclts_cnf->fclts_nr; fcl++) {
		fclt_dbell = &fclts_cnf->fclts[fcl].dbells;

		kfree(fclt_dbell->h2t_data);
	}

	platform_msi_domain_free_irqs(fclts_cnf->dev);
}

struct h2t_data *facility_h2t_dbell_get(int handle, uint32_t dbell)
{
	struct fclts_conf	*fclts_cnf;
	struct fclt		*fclt = facility_get(handle);

	if (!facility_conf_done())
		return ERR_PTR(-EAGAIN);

	fclts_cnf = fclt->fclts_cnf;

	if (dbell >= fclt->dbells.h2t_nr) {
		dev_err(fclts_cnf->dev,
			"Invalid dbell %d for facility %s\n",
			dbell, fclt->name);
		return ERR_PTR(-EINVAL);
	}

	return &fclt->dbells.h2t_data[dbell];
}

static int facility_dma_init(struct fclts_conf *fclts_cnf)
{
	struct device		*dev;
	struct fclt		*fclt;
	struct dma_engs		*dma_engs;
	enum mv_dma_dir		dir;
	int			fcl, dma_nr;
	const enum mv_dma_domain *dma_priority;

	/* allocate dma per facility */
	for (fcl = 0; fcl < fclts_cnf->fclts_nr; fcl++) {
		int fcl_cnf_idx;

		fcl_cnf_idx = facility_get_config_idx(fcl);
		if (fcl_cnf_idx < 0)
			continue;

		fclt = &fclts_cnf->fclts[fcl];

		/* dma device is the host ep device */
		fclt->dma_dev = fclts_cnf->dev;
		dev = fclt->dma_dev;

		dma_nr = facilities[fcl_cnf_idx].dma_eng_nr;

		if (!dma_nr)
			continue;

		dma_priority = facilities[fcl_cnf_idx].dma_priority;

		/* enfore up to 2 DMA engines per facility */
		if (dma_nr > FCLT_MAX_DMA) {
			dev_err(dev, "fcl %d support up to %d dmas\n",
				fcl, FCLT_MAX_DMA);
			return -EINVAL;
		}

		dma_engs = kzalloc(sizeof(*dma_engs), GFP_KERNEL);
		if (!dma_engs)
			return -ENOMEM;

		fclt->dma_engs = dma_engs;
		dma_engs->dma_nr = dma_nr;

		if (dma_nr == 1) {
			struct dma_eng *dma_eng;

			/* default dir, used by single dma engine use-case */
			dir = MV_DMA_TO_HOST;
			dma_eng = &dma_engs->dma_eng[dir];

			dma_eng->dma_hndl = dma_copy_init(1, 1, dma_priority);

			if (!dma_eng->dma_hndl) {
				dev_err(dev, "fcl %d single dma failed alloc\n",
					fcl);
				return -EFAULT;
			}
			dma_eng->dir = dir;

			spin_lock_init(&dma_eng->lock);

		} else if (dma_nr == 2) {
			struct dma_eng *dma_eng;

			dir = MV_DMA_TO_HOST;
			dma_eng = &dma_engs->dma_eng[dir];

			dma_eng->dma_hndl = dma_copy_init(0, 1, dma_priority);
			if (!dma_eng->dma_hndl) {
				dev_err(dev, "fcl %d dma %s failed alloc\n",
					fcl, dma_dir[dir]);
				return -EFAULT;
			}
			dma_eng->dir = dir;
			spin_lock_init(&dma_eng->lock);

			dir = MV_DMA_FROM_HOST;
			dma_eng = &dma_engs->dma_eng[dir];

			dma_eng->dma_hndl = dma_copy_init(1, 0, dma_priority);
			if (!dma_eng->dma_hndl) {
				dev_err(dev, "fcl %d dma %s failed alloc\n",
					fcl, dma_dir[dir]);
				return -EFAULT;
			}
			dma_eng->dir = dir;
			spin_lock_init(&dma_eng->lock);
		}
	}

	return 0;
}


static void facility_dma_release(struct fclts_conf *fclts_cnf)
{
	struct fclt		*fclt;
	int			fcl;

	for (fcl = 0; fcl < fclts_cnf->fclts_nr; fcl++) {
		fclt = &fclts_cnf->fclts[fcl];

		if (fclt->dma_engs)
			kfree(fclt->dma_engs);
	}

	dma_copy_free_all();
}


int mv_facility_conf_init(struct device *dev)
{
	void __iomem		*vaddr;
	struct npu_bar_map	*barmap;
	void			*barmap_addr;
	int			ret;

	if (!dev || !bar0_addr || !bar0_size || !bar2_addr || !bar2_size) {
		dev_err(dev, "facility invalid configuration information\n");
		return -EINVAL;
	}

	if (fclts_conf) {
		dev_err(dev, "mv_conf_init called once\n");
		return 0;
	}

	dev_info(dev, "BAR0 address @ %pK size 0x%lx\n", bar0_addr, bar0_size);
	dev_info(dev, "BAR2 address @ %pK size 0x%lx\n", bar2_addr, bar2_size);

	fclts_conf = kzalloc(sizeof(*fclts_conf), GFP_KERNEL);
	if (!fclts_conf) {
		dev_err(dev, "facility failed to alloc mem\n");
		return -ENOMEM;
	}

	/* set the BAR0 addr/size */
	fclts_conf->shmem_bar[SHM_BAR0].vaddr = bar0_addr;
	fclts_conf->shmem_bar[SHM_BAR0].size = bar0_size;

	/* facility uses the end of BAR2, before pci-bootcmd section */
	fclts_conf->shmem_bar[SHM_BAR2].vaddr = bar2_addr + bar2_size -
		(NPU_BARMAP_PCI_BOOTCMD_SIZE + NPU_BARMAP_BAR2_TOTAL_SIZE);
	fclts_conf->shmem_bar[SHM_BAR2].size = NPU_BARMAP_BAR2_TOTAL_SIZE;

	/* barmap is @ end of BAR2 shmem_bar address */
	barmap_addr = (void*)((u64)fclts_conf->shmem_bar[SHM_BAR2].vaddr +
				NPU_BARMAP_BAR2_FACILITIES_SIZE);

	barmap = (struct npu_bar_map*)barmap_addr;

	dev_info(dev, "Copying target barmap info to end of mapped memory\n");
	memcpy(barmap_addr, (void *)&npu_barmap, sizeof(npu_barmap));

	fclts_conf->barmap_addr = barmap_addr;
	fclts_conf->dev = dev;
	vaddr = ioremap(ARMADA_HOST_BASE, ARMADA_HOST_SIZE);
	if (!vaddr) {
		dev_err(dev, "host address ioremap failed\n");
		ret = PTR_ERR(vaddr);
		goto mem_release;
	}

	fclts_conf->host_map.vaddr = vaddr;
	fclts_conf->host_map.paddr = ARMADA_HOST_BASE;
	fclts_conf->host_map.size = ARMADA_HOST_SIZE;

	dev_info(dev, "Remapped host memory @ %pK size 0x%lX\n",
		fclts_conf->host_map.vaddr,
		fclts_conf->host_map.size);

	/* initialize facilities based on configuration */
	ret = facility_facilities_init(fclts_conf);
	if (ret) {
		dev_err(dev, "facilities init failed %d\n", ret);
		goto iomap_release;
	}

	/* set the control facility barmap */
	fclts_conf->ctrl_map =
		fclts_conf->fclts[MV_FACILITY_CONTROL].memmap.vaddr;

	/* zero all data on this mapping */
	memset_io(fclts_conf->ctrl_map, 0,
		fclts_conf->fclts[MV_FACILITY_CONTROL].memmap.size);

	ret = facility_h2t_dbell_init(fclts_conf);
	if (ret) {
		dev_err(dev, "facility_h2t_dbell_init failed %d\n", ret);
		goto facilities_release;
	}

	ret = facility_t2h_dbell_init(fclts_conf);
	if (ret) {
		dev_err(dev, "facility_t2h_dbell_init failed %d\n", ret);
		goto h2t_dbell_release;
	}

	ret = facility_dma_init(fclts_conf);
	if (ret) {
		dev_err(dev, "facility_dma_init failed %d\n", ret);
		goto t2h_dbell_release;
	}

	ret = facility_sysfs_init(fclts_conf);
	if (ret) {
		dev_err(dev, "facility sysfs init failed %d\n", ret);
		goto dma_release;
	}

	print_hex_dump_debug("npu_barmap", DUMP_PREFIX_OFFSET, 16, 1,
			(void *)barmap_addr, sizeof(npu_barmap), false);

	print_hex_dump_debug("facilities", DUMP_PREFIX_OFFSET, 16, 1,
			(void *)facilities, sizeof(facilities), true);

	dev_info(dev, "facility dma thresholds: H2T > %d, T2H > %d bytes\n",
		DMA_H2T_BYTE_THRSH, DMA_T2H_BYTE_THRSH);

	/* set target cookie in control facility mapped structure */
	fclts_conf->ctrl_map->handshake = CTRL_FCLT_TRGT_INIT;
	fclts_conf->ctrl_map->cookie = ARMADA_FACILITY_COOKIE;

	/* NPU finished barmap configuration, let Host know */
	writel(NPU_BARMAP_COOKIE, &barmap->cookie);

	fclts_conf->conf_done = true;

	INIT_DELAYED_WORK(&fclts_conf->fclt_work, facility_t2h_dbell_worker);
	schedule_delayed_work(&fclts_conf->fclt_work, HZ);

	return 0;

dma_release:
	facility_dma_release(fclts_conf);

t2h_dbell_release:
	facility_t2h_dbell_release(fclts_conf);

h2t_dbell_release:
	facility_h2t_dbell_release(fclts_conf);

facilities_release:
	facility_facilities_release(fclts_conf);

iomap_release:
	iounmap(fclts_conf->host_map.vaddr);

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
	facility_dma_release(fclts_conf);
	facility_t2h_dbell_release(fclts_conf);
	facility_h2t_dbell_release(fclts_conf);
	facility_facilities_release(fclts_conf);
	iounmap(fclts_conf->host_map.vaddr);

	dev_info(fclts_conf->dev, "Facility released");

	kfree(fclts_conf);
	fclts_conf = NULL;
}
EXPORT_SYMBOL_GPL(mv_facility_conf_release);

int mv_facility_is_host_alive(int handle)
{
	struct fclts_conf	*fclts_cnf;
	struct fclt		*fclt;
	int			host_alive = 0;

	fclt = facility_get(handle);
	if (IS_ERR(fclt))
		return PTR_ERR(fclt);

	fclts_cnf = fclt->fclts_cnf;
	if (!(fclts_cnf->ctrl_map->handshake & CTRL_FCLT_HOST_INIT) ||
	     (fclts_cnf->ctrl_map->handshake & CTRL_FCLT_HOST_ALIVE)) {
		/* Report host alive also before it passes initialization phase.
		 * We do not want the facility to restart until this moment
		  since hearbeats are not yet generated.
		 */
		host_alive = 1;
		/* Clean up the flag, so the host state will be updated
		 * next scan after remote hearbeat
		 */
		fclts_cnf->ctrl_map->handshake &= ~CTRL_FCLT_HOST_ALIVE;
		wmb();
	}

	return host_alive;
}
EXPORT_SYMBOL_GPL(mv_facility_is_host_alive);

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

int mv_pci_get_dma_dev_count(int handle)
{
	struct fclt		*fclt;

	if (!facility_conf_done())
		return -EAGAIN;

	fclt = facility_get(handle);
	if (IS_ERR(fclt))
		return PTR_ERR(fclt);

	if (!fclt->dma_engs)
		return 0;

	return fclt->dma_engs->dma_nr;
}
EXPORT_SYMBOL_GPL(mv_pci_get_dma_dev_count);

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


/* "ep_addr" in this routine resembles the Target address */
int mv_pci_sync_dma(int			handle,
		    struct device 	*dev,
		    host_dma_addr_t	host_addr,
		    void		*ep_addr,
		    dma_addr_t		dma_ep_addr,
		    enum mv_dma_dir	dir,
		    u32			size)
{
	struct fclts_conf	*fclts_cnf;
	struct fclt		*fclt;
	int			dma_done;
	dma_addr_t		src, dst;
	struct dma_eng		*dma_eng;
	unsigned long flags;

	(void) dev;

	if (!facility_conf_done())
		return -EAGAIN;

	fclt = facility_get(handle);
	if (IS_ERR(fclt))
		return PTR_ERR(fclt);

	fclts_cnf = fclt->fclts_cnf;

	/* wrong direction value */
	if (dir > MV_DMA_FROM_HOST) {
		dev_err(fclt->dma_dev,
			"facility %s dir %d invalid\n", fclt->name, dir);
		return -EINVAL;
	}

	/* check DMA size threasholds, memcpy fallback */
	if (size <= DMA_H2T_BYTE_THRSH && dir == MV_DMA_FROM_HOST) {
		memcpy_fromio(ep_addr,
			      fclts_cnf->host_map.vaddr + host_addr, size);

		return 0;

	} else if (size <= DMA_T2H_BYTE_THRSH && dir == MV_DMA_TO_HOST){
		memcpy_toio(fclts_cnf->host_map.vaddr + host_addr,
			    ep_addr, size);

		return 0;
	}

	/* no engines for this facility */
	if (!fclt->dma_engs) {
		dev_err(fclt->dma_dev,
			"facility %s had no assigned DMA engine\n", fclt->name);
		return -EINVAL;
	}

	if (dir == MV_DMA_FROM_HOST) {
		src = fclts_cnf->host_map.paddr + host_addr;
		dst = dma_ep_addr;
	} else {
		src = dma_ep_addr;
		dst = fclts_cnf->host_map.paddr + host_addr;
	}

	if (fclt->dma_engs->dma_nr == 1)
		dma_eng = &fclt->dma_engs->dma_eng[MV_DMA_TO_HOST];
	else
		dma_eng = &fclt->dma_engs->dma_eng[dir];

	if (!dma_eng->dma_hndl) {
		dev_err(fclt->dma_dev,
			"facility %s had no registered DMA engine\n",
			fclt->name);
		return -EINVAL;
	}

	spin_lock_irqsave(&dma_eng->lock, flags);

	dev_dbg(fclt->dma_dev,
		"facility %s dma %s do sync dma\n", fclt->name, dma_dir[dir]);

	dma_copy_enq(dma_eng->dma_hndl, src, dst, size, 1);

	dma_done = dma_copy_done(dma_eng->dma_hndl, 1);

	spin_unlock_irqrestore(&dma_eng->lock, flags);

	if (!dma_done) {
		dev_err(fclt->dma_dev,
			"facility %s dma %s failed operation\n",
			fclt->name, dma_dir[dir]);
		return -EAGAIN;
	}
	return 0;
}
EXPORT_SYMBOL_GPL(mv_pci_sync_dma);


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
	struct h2t_data		*h2t_data;
	int			ret;

	(void) cpumask;

	h2t_data = facility_h2t_dbell_get(handle, dbell);
	if (IS_ERR(h2t_data))
		return PTR_ERR(h2t_data);

	fclt = facility_get(handle);
	fclts_cnf = fclt->fclts_cnf;

	ret = request_irq(h2t_data->irq, handler, 0, h2t_data->name, arg);
	if (ret)
		dev_err(fclts_cnf->dev,
			"request dbell irq facility %s dbell %d err %d\n",
			fclt->name, dbell, ret);
	else {
		disable_irq(h2t_data->irq);
		dev_info(fclts_cnf->dev, "%s request_irq = %d\n",
			h2t_data->name, h2t_data->irq);
	}

	return ret;
}
EXPORT_SYMBOL_GPL(mv_request_dbell_irq);


int mv_dbell_enable(int handle, uint32_t dbell)
{
	struct h2t_data		*h2t_data;

	h2t_data = facility_h2t_dbell_get(handle, dbell);
	if (IS_ERR(h2t_data))
		return PTR_ERR(h2t_data);

	enable_irq(h2t_data->irq);

	return 0;
}
EXPORT_SYMBOL_GPL(mv_dbell_enable);


int mv_dbell_disable(int handle, uint32_t dbell)
{
	struct h2t_data		*h2t_data;

	h2t_data = facility_h2t_dbell_get(handle, dbell);
	if (IS_ERR(h2t_data))
		return PTR_ERR(h2t_data);

	disable_irq(h2t_data->irq);

	return 0;
}
EXPORT_SYMBOL_GPL(mv_dbell_disable);


int mv_dbell_disable_nosync(int handle, uint32_t dbell)
{
	struct h2t_data		*h2t_data;

	h2t_data = facility_h2t_dbell_get(handle, dbell);
	if (IS_ERR(h2t_data))
		return PTR_ERR(h2t_data);

	disable_irq_nosync(h2t_data->irq);

	return 0;
}
EXPORT_SYMBOL_GPL(mv_dbell_disable_nosync);


int mv_free_dbell_irq(int handle, uint32_t dbell, void *arg)
{
	struct fclt		*fclt;
	struct fclts_conf	*fclts_cnf;
	struct h2t_data		*h2t_data;

	h2t_data = facility_h2t_dbell_get(handle, dbell);
	if (IS_ERR(h2t_data))
		return PTR_ERR(h2t_data);

	fclt = facility_get(handle);
	fclts_cnf = fclt->fclts_cnf;

	free_irq(h2t_data->irq, arg);
	dev_info(fclts_cnf->dev, "free_irq = %d\n", h2t_data->irq);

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

	if (dbell >= fclt->dbells.t2h_nr) {
		dev_err(fclts_cnf->dev, "facility %s dbell %d invalid\n",
			fclt->name, dbell);
		return -EINVAL;
	}

	dev_dbg(fclts_cnf->dev,
		"invoked for facility %s, dbell-%d\n", fclt->name, dbell);

	if (!fclt->dbells.t2h_msg[dbell].address) {
		dev_err(fclts_cnf->dev, "facility %s dbell %d is not set\n",
			fclt->name, dbell);
		return -EAGAIN;
	}

	writel(fclt->dbells.t2h_msg[dbell].data,
		(void*)fclt->dbells.t2h_msg[dbell].address);

	return 0;
}
EXPORT_SYMBOL_GPL(mv_send_dbell);


int mv_get_bar_mem_map(int handle, mv_bar_map_t *bar_map)
{
	struct fclt	*fclt;

	if (!facility_conf_done())
		return -EAGAIN;

	fclt = facility_get(handle);
	if (IS_ERR(fclt))
		return PTR_ERR(fclt);

	bar_map->addr.target_addr = fclt->memmap.vaddr;
	bar_map->memsize = fclt->memmap.size;

	return 0;
}
EXPORT_SYMBOL_GPL(mv_get_bar_mem_map);


/* this is a MRVL internal routine */
int mv_get_host_mapped_mem_base(u64 *host_virt_addr, size_t *host_mem_size)
{
	if (!facility_conf_done())
		return -EAGAIN;

	if (host_virt_addr)
		*host_virt_addr = (u64)fclts_conf->host_map.vaddr;

	if (host_mem_size)
		*host_mem_size = fclts_conf->host_map.size;

	return 0;
}
EXPORT_SYMBOL_GPL(mv_get_host_mapped_mem_base);
