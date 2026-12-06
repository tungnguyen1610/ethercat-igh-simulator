#include "ecsim/simulation.h"
#include "profile_xml.h"
#include <libxml/parser.h>
#include <stdio.h>
#include <string.h>

static bool
add_node (struct ec_sim_context *ctx, xmlNode *node, int parent, int port)
{
  bool junction = xmlStrEqual (node->name, BAD_CAST "junction");
  if (!junction && !xmlStrEqual (node->name, BAD_CAST "drive"))
    return false;
  size_t count = 1;
  xmlChar *value = xmlGetProp (node, BAD_CAST "count");
  if (value)
    {
      count = 0;
      for (const xmlChar *digit = value; *digit; ++digit)
        {
          if (*digit < '0' || *digit > '9' || count > ECSIM_MAX_SLAVES)
            {
              count = 0;
              break;
            }
          count = count * 10 + (*digit - '0');
        }
      xmlFree (value);
      if (junction || count == 0)
        return false;
    }
  if (count > ECSIM_MAX_SLAVES - ctx->slave_count)
    return false;
  for (size_t n = 0; n < count; ++n)
    {
      size_t i = ctx->slave_count++;
      struct ec_sim_slave *s = &ctx->slaves[i];
      slave_init (s, i, ctx->verbose);
      if (junction)
        slave_set_junction_profile (s);
      if (!load_node_profile (s, node))
        return false;
      for (int p = 0; p < 4; ++p)
        s->ports[p].desc = junction || p < 2 ? 3 : 0;
      s->ports[0].connected_slave = parent;
      s->ports[0].signal_detected = s->ports[0].link_up = true;
      if (parent >= 0)
        {
          struct ec_sim_port *up = &ctx->slaves[parent].ports[port];
          up->connected_slave = i;
          up->link_up = up->signal_detected = true;
        }
      parent = i;
      port = 1;
    }
  xmlNode *children[4] = { 0 };
  for (xmlNode *child = xmlFirstElementChild (node); child;
       child = xmlNextElementSibling (child))
    {
      xmlChar *value = xmlGetProp (child, BAD_CAST "port");
      int p = value && xmlStrlen (value) == 1 ? value[0] - '0' : -1;
      xmlFree (value);
      if (p < 1 || p > 3 || (!junction && p != 1) || children[p])
        return false;
      children[p] = child;
    }
  const int order[] = { 3, 1, 2 };
  for (size_t j = 0; j < 3; ++j)
    {
      int p = order[j];
      if (children[p] && !add_node (ctx, children[p], parent, p))
        return false;
    }
  return true;
}

bool
ec_sim_load_topology (struct ec_sim_context *ctx, const char *path,
                      bool verbose)
{
  xmlDoc *doc = xmlReadFile (path, NULL, XML_PARSE_NONET);
  if (!doc)
    return false;
  xmlNode *root = xmlDocGetRootElement (doc);
  xmlNode *first = root ? xmlFirstElementChild (root) : NULL;
  memset (ctx, 0, sizeof (*ctx));
  ctx->verbose = verbose;
  if (first && xmlNextElementSibling (first))
    fprintf (stderr,
             "%s: expected one master-facing node; nest each downstream "
             "junction inside its parent with port=\"2\" for a P2 link\n",
             path);
  bool ok = !doc->intSubset && root
            && xmlStrEqual (root->name, BAD_CAST "topology") && first
            && !xmlNextElementSibling (first)
            && !xmlHasProp (first, BAD_CAST "port")
            && add_node (ctx, first, -1, 0);
  xmlFreeDoc (doc);
  if (!ok)
    {
      fprintf (stderr, "Invalid simulator topology in %s\n", path);
      return false;
    }
  ctx->topology.slave_count = ctx->slave_count;
  ctx->topology.type = EC_SIM_TOPO_LINEAR;
  for (size_t i = 0; i < ctx->slave_count; ++i)
    if (ctx->slaves[i].is_junction)
      ctx->topology.type = EC_SIM_TOPO_TREE;
  slave_refresh_bus (ctx);
  return true;
}
