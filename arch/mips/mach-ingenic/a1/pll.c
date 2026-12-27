/*
 * A1 pll configuration
 *
 * Copyright (c) 2017 Ingenic Semiconductor Co.,Ltd
 * Author: Zoro <ykli@ingenic.cn>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation; either version 2 of
 * the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston,
 * MA 02111-1307 USA
 */

#define DEBUG
#include <config.h>
#include <common.h>
#include <linux/delay.h>
#include <mach/ingenic.h>
#include <asm/io.h>
#include <linux/errno.h>
#include <asm/arch/cpm.h>
#include <asm/arch/clk.h>
#include <a1_ddr.h>

DECLARE_GLOBAL_DATA_PTR;

struct pll_cfg {
	unsigned apll_freq;
	unsigned mpll_freq;
	unsigned vpll_freq;
	unsigned epll_freq;
	unsigned cdiv;
	unsigned l2div;
	unsigned h0div;
	unsigned h2div;
	unsigned pdiv;
} pll_cfg;

/**
 * Board CPCCR configure.
 * CONFIG_SYS_CPCCR_SEL should be define in [board].h
 */
#define CPCCR_CFG CONFIG_SYS_CPCCR_SEL
#define AHB1CPCCR_CFG CONFIG_SYS_AHB1CPCCR_SEL

/*
 *M    16--2500
 *N    1--63
 *OD0  1--1
 *OD1  2--7
 *Fref 2--1250   EXCLK=24M
 *Fvco = EXCLK*M/N     1250--5000
 *Pllout =  (Fref*m)/(N*OD0*OD1)    25--5000
 */
static unsigned int get_pllreg_value(int freq)
{
	cpm_cpxpcr_t cppcr;
	unsigned int pllfreq = freq / 1000000;
	unsigned int extal = gd->arch.gi->extal / 1000000;
	unsigned nr = 1,nf = 16, od1 =7, od0 = 1;

	/*Unset*/
	if (freq < 25000000 || freq > 5000000000UL){
		error("uboot pll freq  not in range \n");
		return -EINVAL;
	}

	/*Align to extal clk*/
	if (pllfreq%extal  >= extal/2) {
		pllfreq += (extal - pllfreq%extal);
	} else {
		pllfreq -= pllfreq%extal;
	}

	/*caculate nf*/
	do {
		nr++;
		nf = (pllfreq*nr)/extal;
	} while ((nf * extal != nr * pllfreq || nf > 2500) && nr < 63);

	/*caculate od1*/
	while ((nr%od1) && od1 > 2) {
		od1--;
	}
	nr = nr/od1;

	/*caculate od0*/
	od0 = od1;
	while((nr%od0) && od0 > 1) {
		od0--;
	}
	nr = nr/od0;

	cppcr.b.PLLM = nf;
	cppcr.b.PLLN = nr;
	cppcr.b.PLLOD0 = od0;
	cppcr.b.PLLOD1 = od1;

	if(freq <= 800000000) {
		cppcr.b.PLLM *= 2;
		cppcr.b.PLLOD1 *= 2;
	}

	//printf("nf=%d nr = %d od0 = %d od1 = %d\n",nf,nr,od0,od1);
	//printf("cppcr is %x\n",cppcr.d32);

	return cppcr.d32;
}

/*********set CPXPCR register************/
static void pll_set(int pll,int freq)
{
	unsigned int regvalue = get_pllreg_value(freq);
	cpm_cpxpcr_t cppcr;

	if (regvalue == -EINVAL)
		return;

	switch (pll) {
	case APLL:
		/* Init APLL */
		cppcr.d32 = pddr_params->config_sys_apll_mnod;
		cpm_outl(cppcr.d32 | (0x1 << 0), CPM_CPAPCR);
		while(!(cpm_inl(CPM_CPAPCR) & (0x1 << 3)));

		//debug("CPM_CPAPCR %x\n", cpm_inl(CPM_CPAPCR));
		break;

	case MPLL:
		/* Init MPLL */
	cppcr.d32 = pddr_params->config_sys_mpll_mnod;
		cpm_outl(cppcr.d32 | (0x1 << 0), CPM_CPMPCR);
		while(!(cpm_inl(CPM_CPMPCR) & (0x1 << 3)));
		//debug("CPM_CPMPCR %x\n", cpm_inl(CPM_CPMPCR));
		break;
	case VPLL:
		/* Init VPLL */
		cppcr.d32 = CONFIG_SYS_VPLL_MNOD;

		cpm_outl(cppcr.d32 | (0x1 << 0), CPM_CPVPCR);
		while(!(cpm_inl(CPM_CPVPCR) & (0x1 << 3)))
			;
		//debug("CPM_CPVPCR %x\n", cpm_inl(CPM_CPVPCR));
		break;
	case EPLL:
		/* Init EPLL */
		cppcr.d32 = CONFIG_SYS_EPLL_MNOD;

		cpm_outl(cppcr.d32 | (0x1 << 0), CPM_CPEPCR);
		while(!(cpm_inl(CPM_CPEPCR) & (0x1 << 3)))
			;
		//debug("CPM_CPEPCR %x\n", cpm_inl(CPM_CPEPCR));
		break;
	default:
		break;
	}
}

/*
 *bit 20 :22  使能分频值的写功能
 *
 * */
static void cpccr_init(void)
{
	unsigned int cpccr;
	unsigned int ahb1_cpccr;

	//ahb0 ahb2
	/* change div 改变低24位 改变 分频值 */
	cpccr = (cpm_inl(CPM_CPCCR) & (0xff << 24))
		| (pddr_params->config_sys_cpccr_sel & ~(0xff << 24))
		| (7 << 20);

	cpm_outl(cpccr,CPM_CPCCR);

	ahb1_cpccr = (cpm_inl(CPM_AHB1CDR) & 0x3)
		| (pddr_params->config_sys_ahb1cpccr_sel & ~0x3)
		| (0x1 << 8);

	cpm_outl(ahb1_cpccr,CPM_AHB1CDR);
	while(cpm_inl(CPM_CPCSR) & 0xf);

	/* change sel 改变高8位 选择时钟源 */
	cpccr = (pddr_params->config_sys_cpccr_sel & (0xff << 24)) | (cpm_inl(CPM_CPCCR) & ~(0xff << 24));
	cpm_outl(cpccr,CPM_CPCCR);
	ahb1_cpccr = (pddr_params->config_sys_ahb1cpccr_sel & (0x3)) | (cpm_inl(CPM_AHB1CDR) & (~0x3));
	cpm_outl(ahb1_cpccr, CPM_AHB1CDR);
	//debug("cppcr 0x%x\n",cpm_inl(CPM_CPCCR));
}

/* pllfreq align*/
static int inline align_pll(unsigned pllfreq, unsigned alfreq)
{
	int div = 0;
	if (!(pllfreq%alfreq)){
		div = pllfreq/alfreq ? pllfreq/alfreq : 1;
	}
	else{
		error("pll freq is not integer times than cpu freq or/and ddr freq");
		asm volatile ("wait\n\t");
	}
	return alfreq * div;
}

/* Least Common Multiple */
/*
   static unsigned int lcm(unsigned int a, unsigned int b, unsigned int limit)
   {
   unsigned int lcm_unit = a > b ? a : b;
   unsigned int lcm_resv = a > b ? b : a;
   unsigned int lcm = lcm_unit;;

   debug("caculate lcm :a(cpu:%d) and b(ddr%d) 's\t", a, b);
   while (lcm%lcm_resv &&  lcm < limit)
   lcm += lcm_unit;

   if (lcm%lcm_resv){
   error("\n a(cpu %d), b(ddr %d) :	\
   Can not find Least Common Multiple in range of limit\n",
   a, b);
   asm volatile ("wait\n\t");
   }
   debug("lcm is %d\n",lcm);
   return lcm;
   }
   */

/*
 * ***********pll全局变量赋值*********************
 * ***********设置 CPCCR 寄存器所需***************
 * */
static void final_fill_div(int cpll, int pclk)
{
	unsigned cpu_pll_freq = (cpll == APLL)? pll_cfg.apll_freq : pll_cfg.mpll_freq;
	unsigned Periph_pll_freq = (pclk == APLL) ? pll_cfg.apll_freq : pll_cfg.mpll_freq;

	/*DDRDIV*/
	gd->arch.gi->ddr_div = Periph_pll_freq/pddr_params->config_sys_mem_freq;
	/*cdiv*/
	pll_cfg.cdiv = cpu_pll_freq/pddr_params->config_sys_apll_freq;
	switch (Periph_pll_freq/100000000){
		case 10 ... 18:
			pll_cfg.pdiv = 10;
			pll_cfg.h0div = 5;
			pll_cfg.h2div = 5;
			break;
		case 7 ... 9:
			pll_cfg.pdiv = 10;
			pll_cfg.h0div = 5;
			pll_cfg.h2div = 5;
			break;
		default:
			error("Periph pll freq %d is out of range\n", Periph_pll_freq);
	}

	pll_cfg.l2div = 2 ;

	//printf("pll_cfg.pdiv = %d, pll_cfg.h2div = %d, pll_cfg.h0div = %d, pll_cfg.cdiv = %d, pll_cfg.l2div = %d\n",
			//pll_cfg.pdiv,pll_cfg.h2div,pll_cfg.h0div,pll_cfg.cdiv,pll_cfg.l2div);
	return;
}

static int freq_correcting(void)
{
	//	unsigned int pll_freq = 0;
	pll_cfg.mpll_freq = pddr_params->config_sys_mpll_freq > 0 ? pddr_params->config_sys_mpll_freq : 0;
	pll_cfg.apll_freq = pddr_params->config_sys_apll_freq > 0 ? pddr_params->config_sys_apll_freq : 0;
	pll_cfg.vpll_freq = CONFIG_SYS_VPLL_FREQ > 0 ? CONFIG_SYS_VPLL_FREQ : 0;
	pll_cfg.epll_freq = CONFIG_SYS_EPLL_FREQ > 0 ? CONFIG_SYS_EPLL_FREQ : 0;
	if (!pddr_params->config_sys_apll_freq && !pddr_params->config_sys_mem_freq) {
		error("cpufreq = %d and ddrfreq = %d can not be zero, check board config\n",
				pddr_params->config_sys_apll_freq, pddr_params->config_sys_mem_freq);
		asm volatile ("wait\n\t");
	}

#define SEL_MAP(cpu,ddr) ((cpu<<16)|(ddr&0xffff))
#define PLL_MAXVAL (3000000000UL)
	switch (SEL_MAP(CONFIG_CPU_SEL_PLL,CONFIG_DDR_SEL_PLL)) {
		/*	case SEL_MAP(APLL,APLL):
			pll_freq = lcm(gd->arch.gi->cpufreq, gd->arch.gi->ddrfreq, PLL_MAXVAL);
			pll_cfg.apll_freq = align_pll(pll_cfg.apll_freq,pll_freq);
			final_fill_div(APLL, APLL);
			break;
			case SEL_MAP(MPLL,MPLL):
			pll_freq = lcm(gd->arch.gi->cpufreq, gd->arch.gi->ddrfreq, PLL_MAXVAL);
			pll_cfg.mpll_freq = align_pll(pll_cfg.mpll_freq, pll_freq);
			final_fill_div(MPLL, MPLL);
			break;   */
		case SEL_MAP(APLL,MPLL):
			pll_cfg.mpll_freq = align_pll(pll_cfg.mpll_freq, pddr_params->config_sys_mem_freq);
			pll_cfg.apll_freq = align_pll(pll_cfg.apll_freq, pddr_params->config_sys_apll_freq);
			final_fill_div(APLL, MPLL);
			break;
		case SEL_MAP(MPLL,APLL):
			pll_cfg.apll_freq = align_pll(pll_cfg.apll_freq, pddr_params->config_sys_mem_freq);
			pll_cfg.mpll_freq = align_pll(pll_cfg.mpll_freq, pddr_params->config_sys_apll_freq);

			final_fill_div(MPLL, APLL);
			break;
	}

#undef PLL_MAXVAL
#undef SEL_MAP
	return 0;

}

int pll_init(void)
{
	freq_correcting();

	/* set bus selelet to extal */
    cpm_outl((cpm_inl(CPM_CPCCR) & ~(0xff << 24)) | 0x55 << 24, CPM_CPCCR);

	pll_set(APLL,pll_cfg.apll_freq);
	pll_set(MPLL,pll_cfg.mpll_freq);
	pll_set(VPLL,pll_cfg.vpll_freq);
	pll_set(EPLL,pll_cfg.epll_freq);
	cpccr_init();
	{
		unsigned apll, mpll, vpll, epll, cclk, l2clk, h0clk, h2clk, pclk, pll_tmp;
		apll = clk_get_rate(APLL);
		mpll = clk_get_rate(MPLL);
		vpll = clk_get_rate(VPLL);
		epll = clk_get_rate(EPLL);

		printf("\napll_freq = %d \nmpll_freq = %d \nvpll_freq = %d \nepll_freq = %d\n",apll,mpll,vpll,epll);

		if (CONFIG_DDR_SEL_PLL == APLL)
			pll_tmp = apll;
		else
			pll_tmp = mpll;

		gd->arch.gi->ddrfreq = pll_tmp/gd->arch.gi->ddr_div;
		h0clk = pll_tmp/pll_cfg.h0div;
		h2clk = pll_tmp/pll_cfg.h2div;
		pclk = pll_tmp/pll_cfg.pdiv;
		if (CONFIG_CPU_SEL_PLL == APLL)
			pll_tmp = apll;
		else
			pll_tmp = mpll;
		cclk = gd->arch.gi->cpufreq = pll_tmp/pll_cfg.cdiv;
		l2clk = pll_tmp/pll_cfg.l2div;
        printf("cpu clk source: %s\nddr clk source: %s\n", CONFIG_CPU_SEL_PLL == APLL ? "apll" : "mpll",
				CONFIG_DDR_SEL_PLL == APLL ? "apll" : "mpll");
	}
	return 0;
}
