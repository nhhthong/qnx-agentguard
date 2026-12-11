/* SPDX-License-Identifier: MIT */
/* Stand-in for target/qnx/agentd.c's main: every object file is linked, so a core file missing from
 * the qcc agentd build's AGENTD_SRC shows up here as an undefined symbol (make qnx-check). */
int main(void)
{
    return 0;
}
