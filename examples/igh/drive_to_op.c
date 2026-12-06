/* Opt-in IgH application: only run against an isolated simulator master. */
#define _POSIX_C_SOURCE 200809L
#include <ecrt.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "ecsim/profile.h"

static uint64_t now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + t.tv_nsec;
}

int main(int argc, char **argv)
{
    char *end;
    unsigned long count = argc == 2 ? strtoul(argv[1], &end, 10) : 7;
    if (argc > 2 || (argc == 2 && (!*argv[1] || *end)) || !count || count > 32) {
        fprintf(stderr,"Usage: %s [1..32 slaves, default 7]\n",argv[0]); return 2;
    }
    ec_master_t *master = ecrt_request_master(0);
    if (!master) return 2;
    int result = 1;
    ec_master_info_t info;
    if (ecrt_master(master,&info) || info.slave_count != count) {
        fprintf(stderr,"Expected exactly %lu simulator slaves\n",count); goto done;
    }
    for (unsigned i=0;i<count;++i) {
        ec_slave_info_t si;
        if (ecrt_master_get_slave(master,i,&si) || si.vendor_id != ec_vendor ||
            si.product_code != ec_product || si.serial_number != 0x53494d01u+i) {
            fprintf(stderr,"S%u is not the expected simulator identity\n",i); goto done;
        }
    }
    ec_domain_t *domain = ecrt_master_create_domain(master);
    if (!domain) goto done;
    ec_pdo_entry_info_t entries[14];
    for (unsigned i=0;i<14;++i) {
        const struct ec_pdo_entry *p = i<7 ? ec_rx_entries+i : ec_tx_entries+i-7;
        entries[i]=(ec_pdo_entry_info_t){p->index,p->sub,p->bits};
    }
    ec_pdo_info_t pdos[]={{0x1605,7,entries},{0x1a06,7,entries+7}};
    ec_sync_info_t syncs[]={
        {0,EC_DIR_OUTPUT,0,NULL,EC_WD_ENABLE},
        {1,EC_DIR_INPUT,0,NULL,EC_WD_ENABLE},
        {2,EC_DIR_OUTPUT,1,pdos,EC_WD_ENABLE},
        {3,EC_DIR_INPUT,1,pdos+1,EC_WD_ENABLE},
        {.index=0xff}
    };
    ec_slave_config_t *configs[32];
    for (unsigned i=0;i<count;++i) {
        configs[i]=ecrt_master_slave_config(master,0,i,ec_vendor,ec_product);
        if (!configs[i] || ecrt_slave_config_pdos(configs[i],EC_END,syncs)) goto done;
        if (ecrt_slave_config_sdo16(configs[i],0x10f1,2,4)) goto done;
        ecrt_slave_config_dc(configs[i],0x0300,1000000,0,0,0);
        /* Register every non-padding entry; IgH reserves each complete PDO. */
        for (unsigned j=0;j<14;++j) if (entries[j].index &&
            ecrt_slave_config_reg_pdo_entry(configs[i],entries[j].index,
                                           entries[j].subindex,domain,NULL)<0) goto done;
    }
    ecrt_master_application_time(master,now_ns());
    if (ecrt_master_activate(master)) goto done;
    if (!ecrt_domain_data(domain)) goto done;
    uint64_t deadline=now_ns()+UINT64_C(30000000000);
    unsigned stable=0;
    while (now_ns()<deadline) {
        ecrt_master_receive(master);
        ecrt_domain_process(domain);
        ec_domain_state_t ds;
        ecrt_domain_state(domain,&ds);
        int all_op=ds.wc_state==EC_WC_COMPLETE && ds.working_counter==3*count;
        for (unsigned i=0;i<count;++i) {
            ec_slave_config_state_t ss;
            ecrt_slave_config_state(configs[i],&ss);
            all_op &= ss.online && ss.operational && ss.al_state==8;
        }
        stable=all_op ? stable+1 : 0;
        if (stable==100) {
            printf("PASS: %lu slaves OP, WKC %u, DC enabled (100 consecutive cycles)\n",
                   count,ds.working_counter);
            result=0; break;
        }
        ecrt_master_application_time(master,now_ns());
        ecrt_master_sync_reference_clock(master);
        ecrt_master_sync_slave_clocks(master);
        ecrt_domain_queue(domain);
        ecrt_master_send(master);
        struct timespec delay={0,1000000};
        nanosleep(&delay,NULL);
    }
    if (result) fprintf(stderr,"FAIL: OP/complete WKC not reached within 30 seconds\n");
done:
    ecrt_release_master(master);
    return result;
}
