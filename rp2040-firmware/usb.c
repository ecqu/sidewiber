#include "tusb.h"
#include "usb_report_ids.h"
#include "ffb_backend.h"

uint16_t tud_hid_get_report_cb(uint8_t instance,uint8_t report_id,hid_report_type_t report_type,uint8_t*buffer,uint16_t reqlen){
    (void)instance;
    if(report_type!=HID_REPORT_TYPE_FEATURE)return 0u;
    return ffb_backend_get_feature(report_id,buffer,reqlen);
}

void tud_hid_set_report_cb(uint8_t instance,uint8_t report_id,hid_report_type_t report_type,uint8_t const*buffer,uint16_t bufsize){
    (void)instance;
    if(report_type==HID_REPORT_TYPE_OUTPUT){
        ffb_backend_handle_output(report_id,buffer,bufsize);
        return;
    }
    if(report_type==HID_REPORT_TYPE_FEATURE){
        ffb_backend_set_feature(report_id,buffer,bufsize);
    }
}
