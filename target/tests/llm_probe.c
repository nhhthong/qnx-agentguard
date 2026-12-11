/* SPDX-License-Identifier: MIT */
/* llm_probe: POSTs one body through the LLM transport and prints the reply, for host/tests.
 * stdout: the reply body. stderr: "status <code>" or "error <kind>: <reason>".
 * Exit 0 when an HTTP reply was read, 1 on a transport error, 2 on bad usage. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "llm_http.h"

static int usage(void)
{
    fprintf(stderr, "usage: llm_probe [-T on|off] [-c ca_file] [-t timeout_s] [-d body] base_url path\n");
    return 2;
}

int main(int argc, char **argv)
{
    llm_http_cfg_t cfg = { .tls = 1, .timeout_s = 20 };
    const char *body = "{}";
    int opt;
    signal(SIGPIPE, SIG_IGN);
    while ((opt = getopt(argc, argv, "T:c:t:d:")) != -1) {
        switch (opt) {
        case 'T':
            if (strcmp(optarg, "on") && strcmp(optarg, "off"))
                return usage();
            cfg.tls = strcmp(optarg, "on") == 0;
            break;
        case 'c': cfg.ca_file = optarg; break;
        case 't': cfg.timeout_s = atoi(optarg); break;
        case 'd': body = optarg; break;
        default:  return usage();
        }
    }
    if (argc - optind != 2)
        return usage();
    cfg.base_url = argv[optind];

    llm_http_resp_t r;
    if (llm_http_post(&cfg, argv[optind + 1], NULL, body, strlen(body), &r) != 0) {
        fprintf(stderr, "error %s: %s\n", llm_err_name(r.err), r.msg);
        return 1;
    }
    fwrite(r.body, 1, r.body_len, stdout);
    fprintf(stderr, "status %d\n", r.status);
    llm_http_resp_free(&r);
    return 0;
}
