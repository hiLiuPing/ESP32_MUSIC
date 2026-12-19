#ifndef PROJECT_LUMEN_PORT_H
#define PROJECT_LUMEN_PORT_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void lumen_port_start(void);
void lumen_port_tick(void);
bool lumen_port_is_home(void);

#ifdef __cplusplus
}
#endif

#endif
