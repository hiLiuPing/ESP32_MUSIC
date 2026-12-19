#include "lumen/lumen_port.h"
#include "lumen/st7305_bridge.h"

void lumen_task(void *parameter)
{
    (void)parameter;
    lumen_st7305_wait_display();
    lumen_port_start();
    for (;;) {
        lumen_port_tick();
        lumen_st7305_wait();
    }
}
