#include "ecsim/simulation.h"
#include <string.h>
#include "ecsim/bytes.h"

static void put16(uint16_t *a, size_t w, uint16_t v) { a[w] = v; }
static void put32(uint16_t *a, size_t w, uint32_t v)
{
    a[w] = (uint16_t)(v & 0xffffu);
    a[w + 1] = (uint16_t)(v >> 16);
}

void sii_build(struct ec_sim_slave *s)
{
    memset(s->sii, 0, sizeof(s->sii));

    /* SII standard information, word-addressed.  IgH reads these as:
       alias       0x0004
       vendor      0x0008..0x0009
       product     0x000A..0x000B
       revision    0x000C..0x000D
       serial      0x000E..0x000F
    */
    put16(s->sii, 0x0000, 0x0000); /* PDI control */
    put16(s->sii, 0x0001, 0x0000); /* PDI config */
    put16(s->sii, 0x0002, 0x0000); /* sync impulse length */
    put16(s->sii, 0x0003, 0x0000); /* PDI configuration */
    put16(s->sii, 0x0004, s->alias_address);
    put32(s->sii, 0x0008, 0x00000001u); /* vendor */
    put32(s->sii, 0x000A, 0x00010001u); /* product */
    put32(s->sii, 0x000C, 0x00000001u); /* revision */
    put32(s->sii, 0x000E, 0x53494D00u + (uint32_t)s->ring_position + 1u);

    /* No mailbox/PDO categories in M2.  IgH accepts a 0xffff category
       terminator at the first category offset. */
    put16(s->sii, 0x0040, 0xffff);
    put16(s->sii, 0x0041, 0x0000);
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
        return true;
    }

    if (address == ESC_EEPROM_CONTROL && len == 2) {
        out[0] = 0x00;
        out[1] = 0x00;
        return true;
    }

    if (address == ESC_EEPROM_DATA && len >= 2) {
        le16w(out, sii_read_word(s, s->sii_pending_word));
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
