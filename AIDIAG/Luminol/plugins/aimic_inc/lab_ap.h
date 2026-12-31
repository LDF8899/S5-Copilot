#ifndef LUMI_LAB_AP_H
#define LUMI_LAB_AP_H
/* Private, optional ABI v3 service. No credentials cross the plugin boundary.
 * Resolve lazily in UI context. Core pins the provider until the consumer unloads. */
#define LUMI_LAB_AP 0x3150414Cu /* LAP1 */
typedef struct {
    int (*request)(void);  /* 1 started by assistant, 0 shared, <0 refused */
    int (*release)(void);  /* 1 stopped, 0 shared, <0 left running */
} LumiLabAp;
#endif
