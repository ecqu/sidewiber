#include "tusb.h"
#include "usb_report_ids.h"
#include "ffb_backend.h"
#include "debug_serial.h"

uint16_t tud_hid_get_report_cb(uint8_t instance,uint8_t report_id,hid_report_type_t report_type,uint8_t*buffer,uint16_t reqlen){
    (void)instance;
    if(report_type!=HID_REPORT_TYPE_FEATURE)return 0u;
    return ffb_backend_get_feature(report_id,buffer,reqlen);
}

void tud_hid_set_report_cb(uint8_t instance,uint8_t report_id,hid_report_type_t report_type,uint8_t const*buffer,uint16_t bufsize){
    (void)instance;
    if(report_type==HID_REPORT_TYPE_OUTPUT){
        dbg_report("OUT",report_id,buffer,bufsize);
        ffb_backend_handle_output(report_id,buffer,bufsize);
        return;
    }
    if(report_type==HID_REPORT_TYPE_FEATURE){
        dbg_report("FEAT",report_id,buffer,bufsize);
        ffb_backend_set_feature(report_id,buffer,bufsize);
    }
}

/* A SideWinder keeps playing the last effect it was given even if the host
 * vanishes (crash, unplug-of-driver, bus reset) or the PC goes to sleep. */
void tud_mount_cb(void)
{
    DBG_LOG("EVT usb mounted");
}

void tud_umount_cb(void)
{
    DBG_LOG("EVT usb unmounted (host detached or bus reset)");
    ffb_backend_host_detached();
}

void tud_suspend_cb(bool remote_wakeup_en)
{
    (void)remote_wakeup_en;
    DBG_LOG("EVT usb suspended");
    ffb_backend_host_suspended();
}
