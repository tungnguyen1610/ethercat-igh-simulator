#ifndef ECSIM_PROFILE_XML_H
#define ECSIM_PROFILE_XML_H
#include "ecsim/simulation.h"
#include <libxml/tree.h>
bool load_node_profile (struct ec_sim_slave *slave, xmlNode *node);
#endif
