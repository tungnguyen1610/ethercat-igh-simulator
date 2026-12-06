#include "ecsim/simulation.h"
#include <string.h>
#include <assert.h>
#include "ecsim/profile.h"
#include "ecsim/bytes.h"

static void put16(uint16_t *a, size_t w, uint16_t v) { a[w] = v; }
static void put32(uint16_t *a, size_t w, uint32_t v)
{
    a[w] = (uint16_t)(v & 0xffffu);
    a[w + 1] = (uint16_t)(v >> 16);
}

static void category(struct ec_sim_slave *s, size_t *word, uint16_t type,
                     const uint8_t *data, size_t bytes)
{
    assert(bytes % 2 == 0 && *word + 2 + bytes/2 < 256);
    s->sii[(*word)++] = type;
    s->sii[(*word)++] = bytes/2;
    for (size_t i=0; i<bytes; i+=2) s->sii[(*word)++] = le16r(data+i);
}

void sii_build(struct ec_sim_slave *s)
{
    memset(s->sii, 0, sizeof(s->sii));
    const uint32_t vendor = s->is_junction ? ec_junction_vendor : ec_vendor;
    const uint32_t product = s->is_junction ? ec_junction_product : ec_product;
    const uint32_t revision = s->is_junction ? ec_junction_revision : ec_revision;
    put16(s->sii, 0x0004, s->alias_address);
    put32(s->sii, 0x0008, vendor);
    put32(s->sii, 0x000a, product);
    put32(s->sii, 0x000c, revision);
    put32(s->sii, 0x000e, 0x53494d01u + s->ring_position);
    size_t word=0x0040;
    uint8_t data[160]={0};
    const char *name = s->is_junction ? "Example junction ESC simulator" :
                                        "Example CST drive simulator";
    size_t n=strlen(name);
    data[0]=1; data[1]=n; memcpy(data+2,name,n);
    category(s,&word,10,data,(n+3)&~(size_t)1);
    if (s->is_junction) {
        s->sii[word]=0xffff;
        return;
    }
    put16(s->sii, 0x0018, ec_sms[0].start);
    put16(s->sii, 0x0019, ec_sms[0].size);
    put16(s->sii, 0x001a, ec_sms[1].start);
    put16(s->sii, 0x001b, ec_sms[1].size);
    put16(s->sii, 0x001c, 0x0004); /* CoE only, not the ESI's unimplemented FoE */
    memset(data,0,sizeof(data));
    data[3]=1; data[4]=0x0f; data[5]=0x07; /* SDO, SDO Info, PDO assignment */
    category(s,&word,30,data,32);
    memset(data,0,sizeof(data));
    for (unsigned i=0; i<4; ++i) {
        le16w(data+8*i,ec_sms[i].start); le16w(data+8*i+2,ec_sms[i].size);
        data[8*i+4]=ec_sms[i].control; data[8*i+6]=1; data[8*i+7]=i+1;
    }
    category(s,&word,41,data,32);
    for (unsigned dir=0; dir<2; ++dir) {
        const struct ec_pdo_entry *entries=dir ? ec_tx_entries : ec_rx_entries;
        size_t count=dir ? ec_tx_count : ec_rx_count;
        memset(data,0,sizeof(data));
        le16w(data,dir ? ec_tx_index : ec_rx_index);
        data[2]=count; data[3]=dir ? 3 : 2;
        for (size_t i=0; i<count; ++i) {
            uint8_t *entry=data+8+8*i;
            le16w(entry,entries[i].index); entry[2]=entries[i].sub;
            entry[4]=entries[i].type; entry[5]=entries[i].bits;
        }
        category(s,&word,dir ? 50 : 51,data,8+8*count);
    }
    s->sii[word]=0xffff;
}

uint16_t sii_read_word(const struct ec_sim_slave *s, uint16_t word)
{
    return word < 256 ? s->sii[word] : 0xffff;
}

void sii_write_word(struct ec_sim_slave *s, uint16_t word, uint16_t value)
{
    if (word < 256)
        s->sii[word] = value;
}

/* Compatibility with the existing IgH scan transactions. Register layout and
 * timing can evolve here without changing the generic register dispatcher. */
bool sii_register_read(struct ec_sim_slave *s, uint16_t address,
                       uint8_t *out, size_t len)
{
    /* IgH's SII read-check/fetch is an AP/FPRD of 10 bytes at 0x0502.
       The SII value is returned at bytes 6..9. */
    if (address == ESC_EEPROM_CONTROL && len >= 10) {
        out[0] = 0x00; /* command status: not busy, no error */
        out[1] = 0x00;
        le16w(out + 6, sii_read_word(s, s->sii_pending_word));
        le16w(out + 8, sii_read_word(s, s->sii_pending_word + 1));
        return true;
    }

    if (address == ESC_EEPROM_CONTROL && len == 2) {
        out[0] = 0x00;
        out[1] = 0x00;
        return true;
    }

    if (address == ESC_EEPROM_DATA && len >= 2) {
        le16w(out, sii_read_word(s, s->sii_pending_word));
        if (len >= 4) le16w(out + 2, sii_read_word(s, s->sii_pending_word + 1));
        return true;
    }

    return false;
}

bool sii_register_write(struct ec_sim_slave *s, uint16_t address,
                        const uint8_t *data, size_t len)
{
    if (address == ESC_EEPROM_CONTROL && len >= 4) {
        s->sii_cmd = data[1];
        s->sii_pending_word = le16r(data + 2);
        s->sii_busy = false;

        if (s->sii_cmd == 0x02 && len >= 8) {
            uint16_t value = le16r(data + 6);
            sii_write_word(s, s->sii_pending_word, value);
        }
        return true;
    }

    return false;
}
