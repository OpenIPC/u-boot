/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Whether this first stage runs start_ddr_training() after the register
 * table: SVB, the PHY's hardware training, software training (unless the
 * table bypasses it), DDR scrambling and the DMC setting "after training".
 *
 * The vendor's U-Boots for these dies define CONFIG_DDR_TRAINING_V2 in
 * their board headers and so always do. Here that Kconfig symbol is the
 * main U-Boot's training command, off in the fragments. Hi3521DV100 and
 * Hi3520DV400 run the vendor's sequence; Hi3536CV100 keeps what it had.
 */
#ifndef __HI3536C_FIRST_STAGE_TRAINING_H
#define __HI3536C_FIRST_STAGE_TRAINING_H

#if defined(CONFIG_DDR_TRAINING_V2) || defined(CONFIG_TARGET_HI3521DV100_FAMILY)
#define HI_FIRST_STAGE_TRAINING
#endif

#endif
