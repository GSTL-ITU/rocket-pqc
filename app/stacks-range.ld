/* SPDX-License-Identifier: Apache-2.0 */
/*
 * The user-stack range (gen_kobject_list.py registers the stacks in it as
 * user-capable stack objects): the stacks app/stacks-first.ld moved to the
 * start of .noinit, and below them the PQC stack of app/pqc-stack.ld (only
 * data, bss and no other stack between the two). After .noinit, so that
 * these assignments are the last.
 */
z_user_stacks_start = DEFINED(app_pqc_stack_start) ? app_pqc_stack_start : app_user_stacks_start;
z_user_stacks_end = app_user_stacks_end;
