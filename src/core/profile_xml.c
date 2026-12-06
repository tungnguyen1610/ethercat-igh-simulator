#include "profile_xml.h"
#include <libxml/parser.h>
#include <libxml/uri.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>

static bool
named (xmlNode *n, const char *name)
{
  return n && xmlStrEqual (n->name, BAD_CAST name);
}

static xmlNode *
child (xmlNode *parent, const char *name)
{
  for (xmlNode *n = xmlFirstElementChild (parent); n;
       n = xmlNextElementSibling (n))
    if (named (n, name))
      return n;
  return NULL;
}

static bool
number (xmlNode *n, const char *attribute, uint32_t limit, uint32_t *out)
{
  xmlChar *text
      = attribute ? xmlGetProp (n, BAD_CAST attribute) : xmlNodeGetContent (n);
  if (!text)
    return false;
  char *start = (char *)text;
  int base = 10;
  if (!strncasecmp (start, "#x", 2) || !strncasecmp (start, "0x", 2))
    {
      start += 2;
      base = 16;
    }
  char *end;
  errno = 0;
  unsigned long value = strtoul (start, &end, base);
  bool ok = *start && *start != '-' && !*end && !errno && value <= limit;
  if (ok)
    *out = value;
  xmlFree (text);
  return ok;
}

static bool
label (xmlNode *node, char dest[64])
{
  xmlChar *value = xmlNodeGetContent (node);
  bool ok = value && *value && xmlStrlen (value) < 64;
  if (ok)
    strcpy (dest, (char *)value);
  xmlFree (value);
  return ok;
}

static bool
read_pdo (struct ec_sim_slave *s, xmlNode *pdo, unsigned dir, uint16_t index)
{
  size_t count = 0, bytes = 0;
  bool mapped = false;
  for (xmlNode *n = xmlFirstElementChild (pdo); n;
       n = xmlNextElementSibling (n))
    {
      if (!named (n, "Entry"))
        continue;
      uint32_t obj, bits, sub = 0;
      if (count == 8 || !number (child (n, "Index"), NULL, 65535, &obj)
          || (obj && obj < 0x2000) || obj == 0x6502
          || !number (child (n, "BitLen"), NULL, 32, &bits)
          || (bits != 8 && bits != 16 && bits != 32)
          || (child (n, "SubIndex")
              && !number (child (n, "SubIndex"), NULL, 255, &sub)))
        return false;
      xmlChar *type = xmlNodeGetContent (child (n, "DataType"));
      const char *types[]
          = { "SINT", "INT", "DINT", "USINT", "UINT", "UDINT" };
      unsigned code = 0;
      for (unsigned j = 0; j < 6; ++j)
        if (xmlStrEqual (type, BAD_CAST types[j]) && bits == (8u << (j % 3)))
          code = j + 2;
      xmlFree (type);
      if (obj && !code)
        return false;
      char *name = s->entry_names[dir][count];
      strcpy (name, obj ? "Process data" : "Padding");
      if (child (n, "Name") && !label (child (n, "Name"), name))
        return false;
      for (unsigned d = 0; obj && d <= dir; ++d)
        for (size_t j = 0; j < (d == dir ? count : s->entry_count[d]); ++j)
          if (s->entries[d][j].index == obj && s->entries[d][j].sub == sub)
            return false;
      s->entries[dir][count++]
          = (struct ec_pdo_entry){ obj, sub, bits, code ? code : 5, name };
      mapped |= obj != 0;
      bytes += bits / 8;
    }
  s->entry_count[dir] = count;
  s->map_index[dir] = index;
  s->sms[dir + 2].size = bytes;
  return mapped;
}

static bool
read_device (struct ec_sim_slave *s, xmlNode *root, xmlNode *node)
{
  xmlNode *devices = child (child (root, "Descriptions"), "Devices");
  xmlNode *dev = child (devices, "Device");
  xmlNode *type = child (dev, "Type");
  if (!named (root, "EtherCATInfo") || !dev || xmlNextElementSibling (dev)
      || !number (child (child (root, "Vendor"), "Id"), NULL, UINT32_MAX,
                  &s->vendor)
      || !number (type, "ProductCode", UINT32_MAX, &s->product)
      || !number (type, "RevisionNo", UINT32_MAX, &s->revision)
      || !label (type, s->device_name))
    return false;
  if (s->is_junction)
    return !child (dev, "RxPdo") && !child (dev, "TxPdo");

  unsigned sm = 0;
  for (xmlNode *n = xmlFirstElementChild (dev); n;
       n = xmlNextElementSibling (n))
    {
      if (!named (n, "Sm"))
        continue;
      uint32_t start, size, control;
      if (sm == 4 || !number (n, "StartAddress", 65535, &start)
          || start < 0x1000 || !number (n, "ControlByte", 255, &control)
          || !number (n, "DefaultSize", 65535, &size)
          || (sm < 2 && (size < 34 || size > ECSIM_MBOX_SIZE)))
        return false;
      s->sms[sm++] = (struct ec_sm_profile){ start, size, control };
    }
  if (sm != 4)
    return false;
  for (unsigned d = 0; d < 2; ++d)
    {
      const char *selector = d ? "txpdo" : "rxpdo";
      uint32_t wanted = 0;
      if (xmlHasProp (node, BAD_CAST selector)
          && !number (node, selector, 65535, &wanted))
        return false;
      bool found = false;
      for (xmlNode *n = xmlFirstElementChild (dev); n;
           n = xmlNextElementSibling (n))
        {
          if (!named (n, d ? "TxPdo" : "RxPdo"))
            continue;
          uint32_t index;
          if (!number (child (n, "Index"), NULL, 65535, &index))
            return false;
          if (wanted && index != wanted)
            continue;
          unsigned first = d ? 0x1a00 : 0x1600;
          if (found || index < first || index >= first + 512
              || !read_pdo (s, n, d, index))
            return false;
          found = true;
        }
      if (!found)
        return false;
    }
  for (unsigned i = 0; i < 4; ++i)
    {
      unsigned end = s->sms[i].start + s->sms[i].size;
      if (end > 65536)
        return false;
      for (unsigned j = 0; j < i; ++j)
        if (s->sms[j].start < end
            && s->sms[i].start < s->sms[j].start + s->sms[j].size)
          return false;
    }
  ec_od_init (s);
  return true;
}

bool
load_node_profile (struct ec_sim_slave *s, xmlNode *node)
{
  xmlChar *file = xmlGetProp (node, BAD_CAST "profile");
  if (!file)
    return !xmlHasProp (node, BAD_CAST "rxpdo")
           && !xmlHasProp (node, BAD_CAST "txpdo");
  xmlChar *path = xmlBuildURI (file, node->doc->URL);
  xmlDoc *doc
      = path ? xmlReadFile ((char *)path, NULL, XML_PARSE_NONET) : NULL;
  bool ok = doc && !doc->intSubset
            && read_device (s, xmlDocGetRootElement (doc), node);
  if (ok)
    sii_build (s);
  else
    fprintf (stderr, "Unsupported or invalid profile %s at bus position %u\n",
             file, s->ring_position);
  xmlFreeDoc (doc);
  xmlFree (path);
  xmlFree (file);
  return ok;
}
