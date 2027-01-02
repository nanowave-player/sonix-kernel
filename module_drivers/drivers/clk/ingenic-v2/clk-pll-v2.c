#include <linux/iopoll.h>
#include <linux/err.h>
#include <linux/hrtimer.h>
#include <linux/delay.h>
#include <linux/slab.h>
#include <linux/clkdev.h>
#include "clk.h"
#include "clk-pll-v2.h"

#define PLL_TIMEOUT_MS      10

struct ingenic_clk_pll {
	struct clk_hw       hw;
	void __iomem        *lock_reg;
	void __iomem        *con_reg;
	unsigned int        rate_count;

	struct ingenic_pll_hwdesc *hwdesc;
	struct ingenic_pll_rate_table *rate_table;

};

#define to_clk_pll(_hw) container_of(_hw, struct ingenic_clk_pll, hw)

static long ingenic_pll_round_rate(struct clk_hw *hw, unsigned long drate)
{
	struct ingenic_clk_pll *pll = to_clk_pll(hw);
	const struct ingenic_pll_rate_table *rate_table = pll->rate_table;
	int i;

	for (i = 0; i < pll->rate_count; i++) {
		if (drate >= rate_table[i].rate) {
			return  rate_table[i].rate;
		}
	}

	return rate_table[i - 1].rate;

}

static int ingenic_pll_determine_rate(struct clk_hw *hw, struct clk_rate_request *req)
{
	req->rate = ingenic_pll_round_rate(hw, req->rate);
	return 0;
}

static unsigned long ingenic_v2_pll_recalc_rate(struct clk_hw *hw, unsigned long parent_rate)
{
	struct ingenic_clk_pll *pll = to_clk_pll(hw);
	unsigned int val;
	unsigned int m, n, od0, od1;
	unsigned long fout;

	val = readl(pll->con_reg);

	m = (val >> pll->hwdesc->m_sft) & ((1 << pll->hwdesc->m_width) - 1);
	n = (val >> pll->hwdesc->n_sft) & ((1 << pll->hwdesc->n_width) - 1);
	od0 = (val >> pll->hwdesc->od0_sft) & ((1 << pll->hwdesc->od0_width) - 1);
	od1 = (val >> pll->hwdesc->od1_sft) & ((1 << pll->hwdesc->od1_width) - 1);

	if (!od1 || !od0 || !n)
		return 0;
	fout = parent_rate / (od1 * od0) / n * m;

	return fout;
}

static int wait_pll_stable(void __iomem *reg, u32 shift)
{
	u32 value;

	return readl_poll_timeout_atomic(reg, value, value & BIT(shift), 1, PLL_TIMEOUT_MS * 1000);
}

static int ingenic_v2_pll_set_rate(struct clk_hw *hw, unsigned long drate, unsigned long prate)
{
	struct ingenic_clk_pll *pll = to_clk_pll(hw);

	unsigned int m, n, od0, od1;
	unsigned int val, i;

	for (i = 0; i < pll->rate_count; i++) {
		if (drate == pll->rate_table[i].rate) {
			m = pll->rate_table[i].m;
			n = pll->rate_table[i].n;
			od0 = pll->rate_table[i].od0;
			od1 = pll->rate_table[i].od1;
			break;
		}
	}

	if (i == pll->rate_count)
		return -EINVAL;

	writel(0, pll->con_reg);
	val = (m << pll->hwdesc->m_sft) | (n << pll->hwdesc->n_sft) | (od0 << pll->hwdesc->od0_sft) | (od1 << pll->hwdesc->od1_sft) | 1;
	writel(val, pll->con_reg);

	return wait_pll_stable(pll->con_reg, pll->hwdesc->on_bit);
}

static const struct clk_ops ingenic_v2_pll_clk_ops = {
	.recalc_rate = ingenic_v2_pll_recalc_rate,
	.determine_rate = ingenic_pll_determine_rate,
	.set_rate = ingenic_v2_pll_set_rate,
};

static void __init _ingenic_clk_register_pll(struct ingenic_clk_provider *ctx,
        const struct ingenic_pll_clock *pll_clk,
        void __iomem *base)
{
	struct ingenic_clk_pll *pll;
	struct clk *clk;
	struct clk_init_data init = {};
	int ret;

	pll = kzalloc(sizeof(*pll), GFP_KERNEL);
	if (!pll) {
		pr_err("%s: could not allocate pll clk %s\n",
		       __func__, pll_clk->dev_name);
		return;
	}

	init.name = pll_clk->dev_name;
	//  init.flags = pll_clk->flags;
	init.parent_names = &pll_clk->parent_name;
	init.num_parents = 1;
	init.ops = &ingenic_v2_pll_clk_ops;

	pll->hw.init = &init;
	pll->hwdesc = pll_clk->hwdesc;
	pll->con_reg = base + pll_clk->hwdesc->regoff;

	/* Some SoC tables (including X1600) have no sentinel. */
	while (pll->rate_count < pll_clk->rate_count &&
	       pll_clk->rate_table[pll->rate_count].rate)
		pll->rate_count++;
	if (!pll->rate_count)
		goto free_pll;
	pll->rate_table = kmemdup(pll_clk->rate_table,
				   pll->rate_count * sizeof(*pll->rate_table), GFP_KERNEL);
	if (!pll->rate_table)
		goto free_pll;

	clk = clk_register(NULL, &pll->hw);
	if (IS_ERR(clk)) {
		pr_err("%s: failed to register pll clock %s : %ld\n",
		       __func__, pll_clk->dev_name, PTR_ERR(clk));
		kfree(pll->rate_table);
		goto free_pll;
	}

	ingenic_clk_add_lookup(ctx, clk, pll_clk->id);

	ret = clk_register_clkdev(clk, pll_clk->dev_name, NULL);
	if (ret)
		pr_err("%s: failed to register lookup for %s : %d",
		       __func__, pll_clk->dev_name, ret);
	return;

free_pll:
	kfree(pll);
}

void __init ingenic_clk_register_pll(struct ingenic_clk_provider *ctx,
                                     const struct ingenic_pll_clock *pll_list,
                                     unsigned int nr_pll, void __iomem *base)
{
	int cnt;

	for (cnt = 0; cnt < nr_pll; cnt++) {
		_ingenic_clk_register_pll(ctx, &pll_list[cnt], base);
	}
}
