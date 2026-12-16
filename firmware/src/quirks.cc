#include <cstring>

#include "constants.h"
#include "globals.h"
#include "platform.h"
#include "quirks.h"

const uint16_t VENDOR_ID_ELECOM = 0x056e;
const uint16_t PRODUCT_ID_ELECOM_M_XT3URBK = 0x00fb;
const uint16_t PRODUCT_ID_ELECOM_M_XT3DRBK = 0x00fc;
const uint16_t PRODUCT_ID_ELECOM_M_XT4DRBK = 0x00fd;
const uint16_t PRODUCT_ID_ELECOM_M_DT1URBK = 0x00fe;
const uint16_t PRODUCT_ID_ELECOM_M_DT1DRBK = 0x00ff;
const uint16_t PRODUCT_ID_ELECOM_M_HT1URBK = 0x010c;
const uint16_t PRODUCT_ID_ELECOM_M_HT1URBK_019B = 0x019b;
const uint16_t PRODUCT_ID_ELECOM_M_HT1DRBK_010D = 0x010d;
const uint16_t PRODUCT_ID_ELECOM_M_HT1DRBK_011C = 0x011c;
const uint16_t PRODUCT_ID_ELECOM_M_HT1MRBK_01AA = 0x01aa;
const uint16_t PRODUCT_ID_ELECOM_M_HT1MRBK_01AB = 0x01ab;

const uint16_t VENDOR_ID_KENSINGTON = 0x047d;
const uint16_t PRODUCT_ID_KENSINGTON_SLIMBLADE = 0x2041;

const uint16_t VENDOR_ID_CH_PRODUCTS = 0x068e;
const uint16_t PRODUCT_ID_CH_PRODUCTS_DT225 = 0xf700;

const uint16_t VENDOR_ID_3DCONNEXION = 0x256f;
const uint16_t VENDOR_ID_LOGITECH = 0x046D;
const uint16_t PRODUCT_ID_3DCONNEXION_SPACEMOUSE_COMPACT = 0xc635;
const uint16_t PRODUCT_ID_3DCONNEXION_SPACEMOUSE_PRO = 0xc62b;
const uint16_t PRODUCT_ID_3DCONNEXION_SPACEPILOT = 0xc625;

const uint16_t VENDOR_ID_GOOGLE = 0x18d1;
const uint16_t PRODUCT_ID_GOOGLE_STADIA_CONTROLLER = 0x9400;

const uint16_t VENDOR_ID_VALVE = 0x28de;
const uint16_t PRODUCT_ID_VALVE_STEAM_CONTROLLER_PUCK = 0x1304;
const uint16_t PRODUCT_ID_VALVE_STEAM_CONTROLLER = 0x1302;
const uint16_t PRODUCT_ID_VALVE_STEAM_CONTROLLER_BLUETOOTH = 0x1303;

const uint8_t elecom_huge_descriptor[] = {
    0x05, 0x01,        // Usage Page (Generic Desktop Ctrls)
    0x09, 0x02,        // Usage (Mouse)
    0xA1, 0x01,        // Collection (Application)
    0x09, 0x01,        //   Usage (Pointer)
    0xA1, 0x00,        //   Collection (Physical)
    0x85, 0x01,        //     Report ID (1)
    0x95, 0x05,        //     Report Count (5)
    0x75, 0x01,        //     Report Size (1)
    0x05, 0x09,        //     Usage Page (Button)
    0x19, 0x01,        //     Usage Minimum (0x01)
    0x29, 0x05,        //     Usage Maximum (0x05)
    0x15, 0x00,        //     Logical Minimum (0)
    0x25, 0x01,        //     Logical Maximum (1)
    0x81, 0x02,        //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x01,        //     Report Count (1)
    0x75, 0x03,        //     Report Size (3)
    0x81, 0x01,        //     Input (Const,Array,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x75, 0x10,        //     Report Size (16)
    0x95, 0x02,        //     Report Count (2)
    0x05, 0x01,        //     Usage Page (Generic Desktop Ctrls)
    0x09, 0x30,        //     Usage (X)
    0x09, 0x31,        //     Usage (Y)
    0x16, 0x00, 0x80,  //     Logical Minimum (-32768)
    0x26, 0xFF, 0x7F,  //     Logical Maximum (32767)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //   End Collection
    0xA1, 0x00,        //   Collection (Physical)
    0x95, 0x01,        //     Report Count (1)
    0x75, 0x08,        //     Report Size (8)
    0x05, 0x01,        //     Usage Page (Generic Desktop Ctrls)
    0x09, 0x38,        //     Usage (Wheel)
    0x15, 0x81,        //     Logical Minimum (-127)
    0x25, 0x7F,        //     Logical Maximum (127)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //   End Collection
    0xA1, 0x00,        //   Collection (Physical)
    0x95, 0x01,        //     Report Count (1)
    0x75, 0x08,        //     Report Size (8)
    0x05, 0x0C,        //     Usage Page (Consumer)
    0x0A, 0x38, 0x02,  //     Usage (AC Pan)
    0x15, 0x81,        //     Logical Minimum (-127)
    0x25, 0x7F,        //     Logical Maximum (127)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //   End Collection
    0xC0,              // End Collection
    0x06, 0x01, 0xFF,  // Usage Page (Vendor Defined 0xFF01)
    0x09, 0x00,        // Usage (0x00)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x02,        //   Report ID (2)
    0x09, 0x00,        //   Usage (0x00)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0xFF, 0x00,  //   Logical Maximum (255)
    0x75, 0x08,        //   Report Size (8)
    0x95, 0x07,        //   Report Count (7)
    0x81, 0x02,        //   Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              // End Collection
    0x05, 0x0C,        // Usage Page (Consumer)
    0x09, 0x01,        // Usage (Consumer Control)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x05,        //   Report ID (5)
    0x19, 0x00,        //   Usage Minimum (Unassigned)
    0x2A, 0x3C, 0x02,  //   Usage Maximum (AC Format)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0x3C, 0x02,  //   Logical Maximum (572)
    0x95, 0x01,        //   Report Count (1)
    0x75, 0x10,        //   Report Size (16)
    0x81, 0x00,        //   Input (Data,Array,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              // End Collection
    0x05, 0x01,        // Usage Page (Generic Desktop Ctrls)
    0x09, 0x80,        // Usage (Sys Control)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x03,        //   Report ID (3)
    0x19, 0x81,        //   Usage Minimum (Sys Power Down)
    0x29, 0x83,        //   Usage Maximum (Sys Wake Up)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x01,        //   Logical Maximum (1)
    0x75, 0x01,        //   Report Size (1)
    0x95, 0x03,        //   Report Count (3)
    0x81, 0x02,        //   Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x05,        //   Report Count (5)
    0x81, 0x01,        //   Input (Const,Array,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              // End Collection
    0x06, 0xBC, 0xFF,  // Usage Page (Vendor Defined 0xFFBC)
    0x09, 0x88,        // Usage (0x88)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x04,        //   Report ID (4)
    0x95, 0x01,        //   Report Count (1)
    0x75, 0x08,        //   Report Size (8)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0xFF, 0x00,  //   Logical Maximum (255)
    0x19, 0x00,        //   Usage Minimum (0x00)
    0x2A, 0xFF, 0x00,  //   Usage Maximum (0xFF)
    0x81, 0x00,        //   Input (Data,Array,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              // End Collection
    0x06, 0x02, 0xFF,  // Usage Page (Vendor Defined 0xFF02)
    0x09, 0x02,        // Usage (0x02)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x06,        //   Report ID (6)
    0x09, 0x02,        //   Usage (0x02)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0xFF, 0x00,  //   Logical Maximum (255)
    0x75, 0x08,        //   Report Size (8)
    0x95, 0x07,        //   Report Count (7)
    0xB1, 0x02,        //   Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              // End Collection
};

// Elecom Huge wireless, 056e:011c
const uint8_t elecom_huge_descriptor2[] = {
    0x05, 0x01,        // Usage Page (Generic Desktop Ctrls)
    0x09, 0x02,        // Usage (Mouse)
    0xA1, 0x01,        // Collection (Application)
    0x09, 0x01,        //   Usage (Pointer)
    0xA1, 0x00,        //   Collection (Physical)
    0x85, 0x01,        //     Report ID (1)
    0x05, 0x09,        //     Usage Page (Button)
    0x19, 0x01,        //     Usage Minimum (0x01)
    0x29, 0x05,        //     Usage Maximum (0x05)
    0x15, 0x00,        //     Logical Minimum (0)
    0x25, 0x01,        //     Logical Maximum (1)
    0x95, 0x08,        //     Report Count (8)
    0x75, 0x01,        //     Report Size (1)
    0x81, 0x02,        //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x01,        //     Report Count (1)
    0x75, 0x00,        //     Report Size (0)
    0x81, 0x01,        //     Input (Const,Array,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x05, 0x01,        //     Usage Page (Generic Desktop Ctrls)
    0x09, 0x30,        //     Usage (X)
    0x09, 0x31,        //     Usage (Y)
    0x16, 0x00, 0x80,  //     Logical Minimum (-32768)
    0x26, 0xFF, 0x7F,  //     Logical Maximum (32767)
    0x75, 0x10,        //     Report Size (16)
    0x95, 0x02,        //     Report Count (2)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //   End Collection
    0xA1, 0x00,        //   Collection (Physical)
    0x05, 0x01,        //     Usage Page (Generic Desktop Ctrls)
    0x09, 0x38,        //     Usage (Wheel)
    0x15, 0x81,        //     Logical Minimum (-127)
    0x25, 0x7F,        //     Logical Maximum (127)
    0x75, 0x08,        //     Report Size (8)
    0x95, 0x01,        //     Report Count (1)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //   End Collection
    0xA1, 0x00,        //   Collection (Physical)
    0x05, 0x0C,        //     Usage Page (Consumer)
    0x0A, 0x38, 0x02,  //     Usage (AC Pan)
    0x95, 0x01,        //     Report Count (1)
    0x75, 0x08,        //     Report Size (8)
    0x15, 0x81,        //     Logical Minimum (-127)
    0x25, 0x7F,        //     Logical Maximum (127)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //   End Collection
    0xC0,              // End Collection
    0x06, 0x01, 0xFF,  // Usage Page (Vendor Defined 0xFF01)
    0x09, 0x00,        // Usage (0x00)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x02,        //   Report ID (2)
    0x09, 0x00,        //   Usage (0x00)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0xFF, 0x00,  //   Logical Maximum (255)
    0x75, 0x08,        //   Report Size (8)
    0x95, 0x07,        //   Report Count (7)
    0x81, 0x02,        //   Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              // End Collection
    0x05, 0x0C,        // Usage Page (Consumer)
    0x09, 0x01,        // Usage (Consumer Control)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x05,        //   Report ID (5)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0x3C, 0x02,  //   Logical Maximum (572)
    0x19, 0x00,        //   Usage Minimum (Unassigned)
    0x2A, 0x3C, 0x02,  //   Usage Maximum (AC Format)
    0x75, 0x10,        //   Report Size (16)
    0x95, 0x01,        //   Report Count (1)
    0x81, 0x00,        //   Input (Data,Array,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              // End Collection
    0x05, 0x01,        // Usage Page (Generic Desktop Ctrls)
    0x09, 0x80,        // Usage (Sys Control)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x03,        //   Report ID (3)
    0x19, 0x81,        //   Usage Minimum (Sys Power Down)
    0x29, 0x83,        //   Usage Maximum (Sys Wake Up)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x01,        //   Logical Maximum (1)
    0x95, 0x03,        //   Report Count (3)
    0x75, 0x01,        //   Report Size (1)
    0x81, 0x02,        //   Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x01,        //   Report Count (1)
    0x75, 0x05,        //   Report Size (5)
    0x81, 0x01,        //   Input (Const,Array,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              // End Collection
    0x06, 0xBC, 0xFF,  // Usage Page (Vendor Defined 0xFFBC)
    0x09, 0x88,        // Usage (0x88)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x04,        //   Report ID (4)
    0x95, 0x01,        //   Report Count (1)
    0x75, 0x08,        //   Report Size (8)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0xFF, 0x00,  //   Logical Maximum (255)
    0x19, 0x00,        //   Usage Minimum (0x00)
    0x2A, 0xFF, 0x00,  //   Usage Maximum (0xFF)
    0x81, 0x00,        //   Input (Data,Array,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              // End Collection
    0x06, 0x02, 0xFF,  // Usage Page (Vendor Defined 0xFF02)
    0x09, 0x02,        // Usage (0x02)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x06,        //   Report ID (6)
    0x09, 0x02,        //   Usage (0x02)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0xFF, 0x00,  //   Logical Maximum (255)
    0x75, 0x08,        //   Report Size (8)
    0x95, 0x07,        //   Report Count (7)
    0xB1, 0x02,        //   Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              // End Collection
};

// Elecom Huge Plus wired, 056e:01aa
const uint8_t elecom_huge_plus_01aa_descriptor[] = {
    0x05, 0x01,        // Usage Page (Generic Desktop Ctrls)
    0x09, 0x02,        // Usage (Mouse)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x01,        //   Report ID (1)
    0x09, 0x01,        //   Usage (Pointer)
    0xA1, 0x00,        //   Collection (Physical)
    0x05, 0x09,        //     Usage Page (Button)
    0x19, 0x01,        //     Usage Minimum (0x01)
    0x29, 0x05,        //     Usage Maximum (0x05)
    0x15, 0x00,        //     Logical Minimum (0)
    0x25, 0x01,        //     Logical Maximum (1)
    0x75, 0x01,        //     Report Size (1)
    0x95, 0x05,        //     Report Count (5)
    0x81, 0x02,        //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x75, 0x03,        //     Report Size (3)
    0x95, 0x01,        //     Report Count (1)
    0x81, 0x01,        //     Input (Const,Array,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x05, 0x01,        //     Usage Page (Generic Desktop Ctrls)
    0x09, 0x30,        //     Usage (X)
    0x09, 0x31,        //     Usage (Y)
    0x16, 0x01, 0x80,  //     Logical Minimum (-32767)
    0x26, 0xFF, 0x7F,  //     Logical Maximum (32767)
    0x75, 0x10,        //     Report Size (16)
    0x95, 0x02,        //     Report Count (2)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0x09, 0x38,        //     Usage (Wheel)
    0x15, 0x81,        //     Logical Minimum (-127)
    0x25, 0x7F,        //     Logical Maximum (127)
    0x75, 0x08,        //     Report Size (8)
    0x95, 0x01,        //     Report Count (1)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0x05, 0x0C,        //     Usage Page (Consumer)
    0x0A, 0x38, 0x02,  //     Usage (AC Pan)
    0x15, 0x81,        //     Logical Minimum (-127)
    0x25, 0x7F,        //     Logical Maximum (127)
    0x75, 0x08,        //     Report Size (8)
    0x95, 0x01,        //     Report Count (1)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //   End Collection
    0xC0,              // End Collection
    0x05, 0x0C,        // Usage Page (Consumer)
    0x09, 0x01,        // Usage (Consumer Control)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x02,        //   Report ID (2)
    0x15, 0x01,        //   Logical Minimum (1)
    0x26, 0x8C, 0x02,  //   Logical Maximum (652)
    0x19, 0x01,        //   Usage Minimum (Consumer Control)
    0x2A, 0x8C, 0x02,  //   Usage Maximum (AC Send)
    0x75, 0x10,        //   Report Size (16)
    0x95, 0x01,        //   Report Count (1)
    0x81, 0x00,        //   Input (Data,Array,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              // End Collection
    0x05, 0x01,        // Usage Page (Generic Desktop Ctrls)
    0x09, 0x80,        // Usage (Sys Control)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x03,        //   Report ID (3)
    0x09, 0x82,        //   Usage (Sys Sleep)
    0x09, 0x81,        //   Usage (Sys Power Down)
    0x09, 0x83,        //   Usage (Sys Wake Up)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x01,        //   Logical Maximum (1)
    0x19, 0x01,        //   Usage Minimum (Pointer)
    0x29, 0x03,        //   Usage Maximum (0x03)
    0x75, 0x01,        //   Report Size (1)
    0x95, 0x03,        //   Report Count (3)
    0x81, 0x02,        //   Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x05,        //   Report Count (5)
    0x81, 0x01,        //   Input (Const,Array,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              // End Collection
    0x06, 0x01, 0xFF,  // Usage Page (Vendor Defined 0xFF01)
    0x09, 0x00,        // Usage (0x00)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x08,        //   Report ID (8)
    0x09, 0x00,        //   Usage (0x00)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0xFF, 0x00,  //   Logical Maximum (255)
    0x75, 0x08,        //   Report Size (8)
    0x95, 0x07,        //   Report Count (7)
    0x81, 0x02,        //   Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              // End Collection
    0x06, 0x02, 0xFF,  // Usage Page (Vendor Defined 0xFF02)
    0x09, 0x02,        // Usage (0x02)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x06,        //   Report ID (6)
    0x09, 0x02,        //   Usage (0x02)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0xFF, 0x00,  //   Logical Maximum (255)
    0x75, 0x08,        //   Report Size (8)
    0x95, 0x07,        //   Report Count (7)
    0xB1, 0x02,        //   Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              // End Collection
};

// Elecom Huge Plus wireless, 056e:01ab
const uint8_t elecom_huge_plus_01ab_descriptor[] = {
    0x05, 0x01,        // Usage Page (Generic Desktop Ctrls)
    0x09, 0x02,        // Usage (Mouse)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x01,        //   Report ID (1)
    0x09, 0x01,        //   Usage (Pointer)
    0xA1, 0x00,        //   Collection (Physical)
    0x05, 0x09,        //     Usage Page (Button)
    0x19, 0x01,        //     Usage Minimum (0x01)
    0x29, 0x05,        //     Usage Maximum (0x05)
    0x15, 0x00,        //     Logical Minimum (0)
    0x25, 0x01,        //     Logical Maximum (1)
    0x75, 0x01,        //     Report Size (1)
    0x95, 0x05,        //     Report Count (5)
    0x81, 0x02,        //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x75, 0x03,        //     Report Size (3)
    0x95, 0x01,        //     Report Count (1)
    0x81, 0x01,        //     Input (Const,Array,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x05, 0x01,        //     Usage Page (Generic Desktop Ctrls)
    0x09, 0x30,        //     Usage (X)
    0x09, 0x31,        //     Usage (Y)
    0x16, 0x01, 0x80,  //     Logical Minimum (-32767)
    0x26, 0xFF, 0x7F,  //     Logical Maximum (32767)
    0x75, 0x10,        //     Report Size (16)
    0x95, 0x02,        //     Report Count (2)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0x09, 0x38,        //     Usage (Wheel)
    0x15, 0x81,        //     Logical Minimum (-127)
    0x25, 0x7F,        //     Logical Maximum (127)
    0x75, 0x08,        //     Report Size (8)
    0x95, 0x01,        //     Report Count (1)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0x05, 0x0C,        //     Usage Page (Consumer)
    0x0A, 0x38, 0x02,  //     Usage (AC Pan)
    0x15, 0x81,        //     Logical Minimum (-127)
    0x25, 0x7F,        //     Logical Maximum (127)
    0x75, 0x08,        //     Report Size (8)
    0x95, 0x01,        //     Report Count (1)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //   End Collection
    0xC0,              // End Collection
    0x05, 0x0C,        // Usage Page (Consumer)
    0x09, 0x01,        // Usage (Consumer Control)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x02,        //   Report ID (2)
    0x75, 0x10,        //   Report Size (16)
    0x95, 0x01,        //   Report Count (1)
    0x15, 0x01,        //   Logical Minimum (1)
    0x26, 0x8C, 0x02,  //   Logical Maximum (652)
    0x19, 0x01,        //   Usage Minimum (Consumer Control)
    0x2A, 0x8C, 0x02,  //   Usage Maximum (AC Send)
    0x81, 0x00,        //   Input (Data,Array,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              // End Collection
    0x05, 0x01,        // Usage Page (Generic Desktop Ctrls)
    0x09, 0x80,        // Usage (Sys Control)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x03,        //   Report ID (3)
    0x09, 0x82,        //   Usage (Sys Sleep)
    0x09, 0x81,        //   Usage (Sys Power Down)
    0x09, 0x83,        //   Usage (Sys Wake Up)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x01,        //   Logical Maximum (1)
    0x19, 0x01,        //   Usage Minimum (Pointer)
    0x29, 0x03,        //   Usage Maximum (0x03)
    0x75, 0x01,        //   Report Size (1)
    0x95, 0x03,        //   Report Count (3)
    0x81, 0x02,        //   Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x05,        //   Report Count (5)
    0x81, 0x01,        //   Input (Const,Array,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              // End Collection
    0x06, 0x00, 0xFF,  // Usage Page (Vendor Defined 0xFF00)
    0x09, 0x00,        // Usage (0x00)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x05,        //   Report ID (5)
    0x09, 0x00,        //   Usage (0x00)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0xFF, 0x00,  //   Logical Maximum (255)
    0x75, 0x08,        //   Report Size (8)
    0x95, 0x07,        //   Report Count (7)
    0x81, 0x02,        //   Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x09, 0x01,        //   Usage (0x01)
    0x91, 0x02,        //   Output (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0x09, 0x02,        //   Usage (0x02)
    0xB1, 0x02,        //   Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              // End Collection
    0x06, 0x01, 0xFF,  // Usage Page (Vendor Defined 0xFF01)
    0x09, 0x00,        // Usage (0x00)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x04,        //   Report ID (4)
    0x09, 0x01,        //   Usage (0x01)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0xFF, 0x00,  //   Logical Maximum (255)
    0x75, 0x08,        //   Report Size (8)
    0x95, 0x07,        //   Report Count (7)
    0x81, 0x02,        //   Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x09, 0x01,        //   Usage (0x01)
    0x91, 0x02,        //   Output (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0x09, 0x02,        //   Usage (0x02)
    0xB1, 0x02,        //   Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              // End Collection
};

const uint8_t kensington_slimblade_descriptor[] = {
    0x05, 0x01,        // Usage Page (Generic Desktop Ctrls)
    0x09, 0x02,        // Usage (Mouse)
    0xA1, 0x01,        // Collection (Application)
    0x09, 0x01,        //   Usage (Pointer)
    0xA1, 0x00,        //   Collection (Physical)
    0x05, 0x09,        //     Usage Page (Button)
    0x19, 0x01,        //     Usage Minimum (0x01)
    0x29, 0x02,        //     Usage Maximum (0x02)
    0x15, 0x00,        //     Logical Minimum (0)
    0x25, 0x01,        //     Logical Maximum (1)
    0x95, 0x02,        //     Report Count (2)
    0x75, 0x01,        //     Report Size (1)
    0x81, 0x02,        //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x01,        //     Report Count (1)
    0x75, 0x06,        //     Report Size (6)
    0x81, 0x03,        //     Input (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x05, 0x01,        //     Usage Page (Generic Desktop Ctrls)
    0x09, 0x30,        //     Usage (X)
    0x09, 0x31,        //     Usage (Y)
    0x09, 0x38,        //     Usage (Wheel)
    0x15, 0x81,        //     Logical Minimum (-127)
    0x25, 0x7F,        //     Logical Maximum (127)
    0x75, 0x08,        //     Report Size (8)
    0x95, 0x03,        //     Report Count (3)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0x06, 0x00, 0xFF,  //     Usage Page (Vendor Defined 0xFF00)
    0x19, 0x01,        //     Usage Minimum (0x01)
    0x29, 0x02,        //     Usage Maximum (0x02)
    0x15, 0x00,        //     Logical Minimum (0)
    0x25, 0x01,        //     Logical Maximum (1)
    0x95, 0x02,        //     Report Count (2)
    0x75, 0x01,        //     Report Size (1)
    0x81, 0x02,        //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x01,        //     Report Count (1)
    0x75, 0x06,        //     Report Size (6)
    0x81, 0x03,        //     Input (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //   End Collection
    0xC0,              // End Collection
};

const uint8_t ch_products_dt225_descriptor[] = {
    0x05, 0x01,  // Usage Page (Generic Desktop Ctrls)
    0x09, 0x02,  // Usage (Mouse)
    0xA1, 0x01,  // Collection (Application)
    0x09, 0x01,  //   Usage (Pointer)
    0xA1, 0x00,  //   Collection (Physical)
    0x05, 0x09,  //     Usage Page (Button)
    0x19, 0x01,  //     Usage Minimum (0x01)
    0x29, 0x01,  //     Usage Maximum (0x01)
    0x15, 0x00,  //     Logical Minimum (0)
    0x25, 0x01,  //     Logical Maximum (1)
    0x95, 0x04,  //     Report Count (4)
    0x75, 0x01,  //     Report Size (1)
    0x81, 0x02,  //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x01,  //     Report Count (1)
    0x75, 0x04,  //     Report Size (4)
    0x81, 0x01,  //     Input (Const,Array,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x05, 0x01,  //     Usage Page (Generic Desktop Ctrls)
    0x09, 0x30,  //     Usage (X)
    0x09, 0x31,  //     Usage (Y)
    0x15, 0x81,  //     Logical Minimum (-127)
    0x25, 0x7F,  //     Logical Maximum (127)
    0x75, 0x08,  //     Report Size (8)
    0x95, 0x02,  //     Report Count (2)
    0x81, 0x06,  //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,        //   End Collection
    0xC0,        // End Collection
};

const uint8_t spacemouse_compact_descriptor[] = {
    0x05, 0x01,        // Usage Page (Generic Desktop Ctrls)
    0x09, 0x08,        // Usage (Multi-axis Controller)
    0xA1, 0x01,        // Collection (Application)
    0xA1, 0x00,        //   Collection (Physical)
    0x85, 0x01,        //     Report ID (1)
    0x16, 0xA2, 0xFE,  //     Logical Minimum (-350)
    0x26, 0x5E, 0x01,  //     Logical Maximum (350)
    0x36, 0x88, 0xFA,  //     Physical Minimum (-1400)
    0x46, 0x78, 0x05,  //     Physical Maximum (1400)
    0x55, 0x0C,        //     Unit Exponent (-4)
    0x65, 0x11,        //     Unit (System: SI Linear, Length: Centimeter)
    0x09, 0x30,        //     Usage (X)
    0x09, 0x31,        //     Usage (Y)
    0x09, 0x32,        //     Usage (Z)
    0x75, 0x10,        //     Report Size (16)
    0x95, 0x03,        //     Report Count (3)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //   End Collection
    0xA1, 0x00,        //   Collection (Physical)
    0x85, 0x02,        //     Report ID (2)
    0x09, 0x33,        //     Usage (Rx)
    0x09, 0x34,        //     Usage (Ry)
    0x09, 0x35,        //     Usage (Rz)
    0x75, 0x10,        //     Report Size (16)
    0x95, 0x03,        //     Report Count (3)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //   End Collection
    0xA1, 0x02,        //   Collection (Logical)
    0x85, 0x03,        //     Report ID (3)
    0x05, 0x01,        //     Usage Page (Generic Desktop Ctrls)
    0x05, 0x09,        //     Usage Page (Button)
    0x19, 0x01,        //     Usage Minimum (0x01)
    0x29, 0x02,        //     Usage Maximum (0x02)
    0x15, 0x00,        //     Logical Minimum (0)
    0x25, 0x01,        //     Logical Maximum (1)
    0x35, 0x00,        //     Physical Minimum (0)
    0x45, 0x01,        //     Physical Maximum (1)
    0x75, 0x01,        //     Report Size (1)
    0x95, 0x02,        //     Report Count (2)
    0x81, 0x02,        //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x0E,        //     Report Count (14)
    0x81, 0x03,        //     Input (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //   End Collection
    0xA1, 0x02,        //   Collection (Logical)
    0x85, 0x04,        //     Report ID (4)
    0x05, 0x08,        //     Usage Page (LEDs)
    0x09, 0x4B,        //     Usage (Generic Indicator)
    0x15, 0x00,        //     Logical Minimum (0)
    0x25, 0x01,        //     Logical Maximum (1)
    0x95, 0x01,        //     Report Count (1)
    0x75, 0x01,        //     Report Size (1)
    0x91, 0x02,        //     Output (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0x95, 0x01,        //     Report Count (1)
    0x75, 0x07,        //     Report Size (7)
    0x91, 0x03,        //     Output (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //   End Collection
    0x06, 0x00, 0xFF,  //   Usage Page (Vendor Defined 0xFF00)
    0x09, 0x01,        //   Usage (0x01)
    0xA1, 0x02,        //   Collection (Logical)
    0x15, 0x80,        //     Logical Minimum (-128)
    0x25, 0x7F,        //     Logical Maximum (127)
    0x75, 0x08,        //     Report Size (8)
    0x09, 0x3A,        //     Usage (0x3A)
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x05,        //       Report ID (5)
    0x09, 0x20,        //       Usage (0x20)
    0x95, 0x01,        //       Report Count (1)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x06,        //       Report ID (6)
    0x09, 0x21,        //       Usage (0x21)
    0x95, 0x01,        //       Report Count (1)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x07,        //       Report ID (7)
    0x09, 0x22,        //       Usage (0x22)
    0x95, 0x01,        //       Report Count (1)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x08,        //       Report ID (8)
    0x09, 0x23,        //       Usage (0x23)
    0x95, 0x07,        //       Report Count (7)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x09,        //       Report ID (9)
    0x09, 0x24,        //       Usage (0x24)
    0x95, 0x07,        //       Report Count (7)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x0A,        //       Report ID (10)
    0x09, 0x25,        //       Usage (0x25)
    0x95, 0x07,        //       Report Count (7)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x0B,        //       Report ID (11)
    0x09, 0x26,        //       Usage (0x26)
    0x95, 0x01,        //       Report Count (1)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x13,        //       Report ID (19)
    0x09, 0x2E,        //       Usage (0x2E)
    0x95, 0x01,        //       Report Count (1)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x19,        //       Report ID (25)
    0x09, 0x31,        //       Usage (0x31)
    0x95, 0x04,        //       Report Count (4)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x1A,        //       Report ID (26)
    0x09, 0x32,        //       Usage (0x32)
    0x95, 0x07,        //       Report Count (7)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xC0,              //   End Collection
    0xC0,              // End Collection
};

const uint8_t spacemouse_pro_descriptor[] = {
    0x05, 0x01,        // Usage Page (Generic Desktop Ctrls)
    0x09, 0x08,        // Usage (Multi-axis Controller)
    0xA1, 0x01,        // Collection (Application)
    0xA1, 0x00,        //   Collection (Physical)
    0x85, 0x01,        //     Report ID (1)
    0x16, 0xA2, 0xFE,  //     Logical Minimum (-350)
    0x26, 0x5E, 0x01,  //     Logical Maximum (350)
    0x36, 0x88, 0xFA,  //     Physical Minimum (-1400)
    0x46, 0x78, 0x05,  //     Physical Maximum (1400)
    0x55, 0x0C,        //     Unit Exponent (-4)
    0x65, 0x11,        //     Unit (System: SI Linear, Length: Centimeter)
    0x09, 0x30,        //     Usage (X)
    0x09, 0x31,        //     Usage (Y)
    0x09, 0x32,        //     Usage (Z)
    0x75, 0x10,        //     Report Size (16)
    0x95, 0x03,        //     Report Count (3)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //   End Collection
    0xA1, 0x00,        //   Collection (Physical)
    0x85, 0x02,        //     Report ID (2)
    0x09, 0x33,        //     Usage (Rx)
    0x09, 0x34,        //     Usage (Ry)
    0x09, 0x35,        //     Usage (Rz)
    0x75, 0x10,        //     Report Size (16)
    0x95, 0x03,        //     Report Count (3)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //   End Collection
    0xA1, 0x02,        //   Collection (Logical)
    0x85, 0x03,        //     Report ID (3)
    0x05, 0x01,        //     Usage Page (Generic Desktop Ctrls)
    0x05, 0x09,        //     Usage Page (Button)
    0x19, 0x01,        //     Usage Minimum (0x01)
    0x29, 0x03,        //     Usage Maximum (0x03)
    0x15, 0x00,        //     Logical Minimum (0)
    0x25, 0x01,        //     Logical Maximum (1)
    0x35, 0x00,        //     Physical Minimum (0)
    0x45, 0x01,        //     Physical Maximum (1)
    0x75, 0x01,        //     Report Size (1)
    0x95, 0x03,        //     Report Count (3)
    0x81, 0x02,        //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x01,        //     Report Count (1)
    0x81, 0x03,        //     Input (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x19, 0x05,        //     Usage Minimum (0x05)
    0x29, 0x06,        //     Usage Maximum (0x06)
    0x95, 0x02,        //     Report Count (2)
    0x81, 0x02,        //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x02,        //     Report Count (2)
    0x81, 0x03,        //     Input (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x09, 0x09,        //     Usage (0x09)
    0x95, 0x01,        //     Report Count (1)
    0x81, 0x02,        //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x03,        //     Report Count (3)
    0x81, 0x03,        //     Input (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x19, 0x0D,        //     Usage Minimum (0x0D)
    0x29, 0x10,        //     Usage Maximum (0x10)
    0x95, 0x04,        //     Report Count (4)
    0x81, 0x02,        //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x06,        //     Report Count (6)
    0x81, 0x03,        //     Input (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x19, 0x17,        //     Usage Minimum (0x17)
    0x29, 0x1B,        //     Usage Maximum (0x1B)
    0x95, 0x05,        //     Report Count (5)
    0x81, 0x02,        //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x15,        //     Report Count (21)
    0x81, 0x03,        //     Input (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //   End Collection
    0xA1, 0x02,        //   Collection (Logical)
    0x85, 0x04,        //     Report ID (4)
    0x05, 0x08,        //     Usage Page (LEDs)
    0x09, 0x4B,        //     Usage (Generic Indicator)
    0x15, 0x00,        //     Logical Minimum (0)
    0x25, 0x01,        //     Logical Maximum (1)
    0x95, 0x01,        //     Report Count (1)
    0x75, 0x01,        //     Report Size (1)
    0x91, 0x02,        //     Output (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0x95, 0x01,        //     Report Count (1)
    0x75, 0x07,        //     Report Size (7)
    0x91, 0x03,        //     Output (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //   End Collection
    0x06, 0x00, 0xFF,  //   Usage Page (Vendor Defined 0xFF00)
    0x09, 0x01,        //   Usage (0x01)
    0xA1, 0x02,        //   Collection (Logical)
    0x15, 0x80,        //     Logical Minimum (-128)
    0x25, 0x7F,        //     Logical Maximum (127)
    0x75, 0x08,        //     Report Size (8)
    0x09, 0x3A,        //     Usage (0x3A)
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x05,        //       Report ID (5)
    0x09, 0x20,        //       Usage (0x20)
    0x95, 0x01,        //       Report Count (1)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x06,        //       Report ID (6)
    0x09, 0x21,        //       Usage (0x21)
    0x95, 0x01,        //       Report Count (1)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x07,        //       Report ID (7)
    0x09, 0x22,        //       Usage (0x22)
    0x95, 0x01,        //       Report Count (1)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x08,        //       Report ID (8)
    0x09, 0x23,        //       Usage (0x23)
    0x95, 0x07,        //       Report Count (7)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x09,        //       Report ID (9)
    0x09, 0x24,        //       Usage (0x24)
    0x95, 0x07,        //       Report Count (7)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x0A,        //       Report ID (10)
    0x09, 0x25,        //       Usage (0x25)
    0x95, 0x07,        //       Report Count (7)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x0B,        //       Report ID (11)
    0x09, 0x26,        //       Usage (0x26)
    0x95, 0x01,        //       Report Count (1)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x13,        //       Report ID (19)
    0x09, 0x2E,        //       Usage (0x2E)
    0x95, 0x01,        //       Report Count (1)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x14,        //       Report ID (20)
    0x09, 0x2F,        //       Usage (0x2F)
    0x95, 0x04,        //       Report Count (4)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x15,        //       Report ID (21)
    0x09, 0x30,        //       Usage (0x30)
    0x95, 0x01,        //       Report Count (1)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x16,        //       Report ID (22)
    0x19, 0x01,        //       Usage Minimum (0x01)
    0x29, 0x1F,        //       Usage Maximum (0x1F)
    0x15, 0x00,        //       Logical Minimum (0)
    0x25, 0x01,        //       Logical Maximum (1)
    0x35, 0x00,        //       Physical Minimum (0)
    0x45, 0x01,        //       Physical Maximum (1)
    0x75, 0x01,        //       Report Size (1)
    0x95, 0x1F,        //       Report Count (31)
    0x81, 0x02,        //       Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x01,        //       Report Count (1)
    0x81, 0x03,        //       Input (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //     End Collection
    0xC0,              //   End Collection
    0xC0,              // End Collection
};

const uint8_t spacepilot_descriptor[] = {
    0x05, 0x01,        // Usage Page (Generic Desktop Ctrls)
    0x09, 0x08,        // Usage (Multi-axis Controller)
    0xA1, 0x01,        // Collection (Application)
    0xA1, 0x00,        //   Collection (Physical)
    0x85, 0x01,        //     Report ID (1)
    0x16, 0x0C, 0xFE,  //     Logical Minimum (-500)
    0x26, 0xF4, 0x01,  //     Logical Maximum (500)
    0x36, 0x00, 0x80,  //     Physical Minimum (-32768)
    0x46, 0xFF, 0x7F,  //     Physical Maximum (32767)
    0x09, 0x30,        //     Usage (X)
    0x09, 0x31,        //     Usage (Y)
    0x09, 0x32,        //     Usage (Z)
    0x75, 0x10,        //     Report Size (16)
    0x95, 0x03,        //     Report Count (3)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //   End Collection
    0xA1, 0x00,        //   Collection (Physical)
    0x85, 0x02,        //     Report ID (2)
    0x09, 0x33,        //     Usage (Rx)
    0x09, 0x34,        //     Usage (Ry)
    0x09, 0x35,        //     Usage (Rz)
    0x75, 0x10,        //     Report Size (16)
    0x95, 0x03,        //     Report Count (3)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //   End Collection
    0xA1, 0x02,        //   Collection (Logical)
    0x85, 0x03,        //     Report ID (3)
    0x05, 0x01,        //     Usage Page (Generic Desktop Ctrls)
    0x05, 0x09,        //     Usage Page (Button)
    0x19, 0x01,        //     Usage Minimum (0x01)
    0x29, 0x15,        //     Usage Maximum (0x15)
    0x15, 0x00,        //     Logical Minimum (0)
    0x25, 0x01,        //     Logical Maximum (1)
    0x35, 0x00,        //     Physical Minimum (0)
    0x45, 0x01,        //     Physical Maximum (1)
    0x75, 0x01,        //     Report Size (1)
    0x95, 0x15,        //     Report Count (21)
    0x81, 0x02,        //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x03,        //     Report Count (3)
    0x81, 0x03,        //     Input (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //   End Collection
    0xA1, 0x02,        //   Collection (Logical)
    0x85, 0x04,        //     Report ID (4)
    0x05, 0x08,        //     Usage Page (LEDs)
    0x19, 0x4B,        //     Usage Minimum (Generic Indicator)
    0x29, 0x4E,        //     Usage Maximum (0x4E)
    0x15, 0x00,        //     Logical Minimum (0)
    0x25, 0x01,        //     Logical Maximum (1)
    0x95, 0x04,        //     Report Count (4)
    0x75, 0x01,        //     Report Size (1)
    0x91, 0x02,        //     Output (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0x95, 0x01,        //     Report Count (1)
    0x75, 0x04,        //     Report Size (4)
    0x91, 0x03,        //     Output (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //   End Collection
    0x06, 0x00, 0xFF,  //   Usage Page (Vendor Defined 0xFF00)
    0x09, 0x01,        //   Usage (0x01)
    0xA1, 0x02,        //   Collection (Logical)
    0x15, 0x80,        //     Logical Minimum (-128)
    0x25, 0x7F,        //     Logical Maximum (127)
    0x75, 0x08,        //     Report Size (8)
    0x09, 0x3A,        //     Usage (0x3A)
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x05,        //       Report ID (5)
    0x09, 0x20,        //       Usage (0x20)
    0x95, 0x01,        //       Report Count (1)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x06,        //       Report ID (6)
    0x09, 0x21,        //       Usage (0x21)
    0x95, 0x01,        //       Report Count (1)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x07,        //       Report ID (7)
    0x09, 0x22,        //       Usage (0x22)
    0x95, 0x01,        //       Report Count (1)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x08,        //       Report ID (8)
    0x09, 0x23,        //       Usage (0x23)
    0x95, 0x07,        //       Report Count (7)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x09,        //       Report ID (9)
    0x09, 0x24,        //       Usage (0x24)
    0x95, 0x07,        //       Report Count (7)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x0A,        //       Report ID (10)
    0x09, 0x25,        //       Usage (0x25)
    0x95, 0x07,        //       Report Count (7)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x0B,        //       Report ID (11)
    0x09, 0x26,        //       Usage (0x26)
    0x95, 0x01,        //       Report Count (1)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x0C,        //       Report ID (12)
    0x09, 0x27,        //       Usage (0x27)
    0x95, 0x03,        //       Report Count (3)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x0D,        //       Report ID (13)
    0x09, 0x28,        //       Usage (0x28)
    0x95, 0x07,        //       Report Count (7)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x0E,        //       Report ID (14)
    0x09, 0x29,        //       Usage (0x29)
    0x95, 0x06,        //       Report Count (6)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x0F,        //       Report ID (15)
    0x09, 0x2A,        //       Usage (0x2A)
    0x95, 0x01,        //       Report Count (1)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x10,        //       Report ID (16)
    0x09, 0x2C,        //       Usage (0x2C)
    0x95, 0x01,        //       Report Count (1)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x11,        //       Report ID (17)
    0x09, 0x2C,        //       Usage (0x2C)
    0x95, 0x01,        //       Report Count (1)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xA1, 0x02,        //     Collection (Logical)
    0x85, 0x12,        //       Report ID (18)
    0x09, 0x2B,        //       Usage (0x2B)
    0x95, 0x06,        //       Report Count (6)
    0xB1, 0x02,        //       Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0,              //     End Collection
    0xC0,              //   End Collection
    0xC0,              // End Collection
};

constexpr uint32_t stadia_mapping[][2] = {
    { 0x00090001, 0x00090004 },
    { 0x00090002, 0x00090001 },
    { 0x00090003, 0x00090002 },
    { 0x00090004, 0x00090005 },
    { 0x00090005, 0x00090007 },
    { 0x00090006, 0x00090008 },
    { 0x00090007, 0x00090014 },
    { 0x00090008, 0x00090013 },
    { 0x00090009, 0x0009000b },
    { 0x0009000a, 0x0009000c },
    { 0x0009000b, 0x0009000e },
    { 0x0009000c, 0x0009000f },
    { 0x0009000e, 0x00090012 },
    { 0x0009000f, 0x00090011 },
    { 0x00010033, 0x000200c5 },
    { 0x00010034, 0x000200c4 },
};
// A definition with fewer entries than the size in quirks.h would be padded with zeros.
static_assert(stadia_mapping[sizeof(stadia_mapping) / sizeof(stadia_mapping[0]) - 1][0] != 0);

const uint32_t xbox_mapping32[][2] = {
    { 0x00090001, 0x00090007 },
    { 0x00090002, 0x00090005 },
    { 0x00090003, 0x00090006 },
    { 0x00090004, 0x00090008 },
    { 0x00090005, 0x0009000d },
    { 0x00090006, 0x0009000e },
    { 0x00090009, 0x00090004 },
    { 0x0009000a, 0x00090003 },
    { 0x0009000b, 0x0009000f },
    { 0x0009000c, 0x00090010 },
    { 0x00010033, 0x000200c5 },
    { 0x00010034, 0x000200c4 },
    { 0xfff90001, 0x0009000b },
    { 0xfff90002, 0x0009000c },
    { 0xfff90003, 0x00090009 },
    { 0xfff90004, 0x0009000a },
};

const uint32_t xbox_mapping7[][2] = {
    { 0x0009000d, 0x00090011 },
};

const uint32_t xbox_bluetooth_mapping[][2] = {
    { 0x00090001, 0x00090004 },
    { 0x00090002, 0x00090001 },
    { 0x00090003, 0x00090002 },
    { 0x00090004, 0x00090005 },
    { 0x00090005, 0x00090007 },
    { 0x00090006, 0x00090008 },
    { 0x00090009, 0x0009000b },
    { 0x0009000a, 0x0009000c },
    { 0x0009000b, 0x0009000e },
    { 0x0009000c, 0x0009000f },
    { 0x0009000e, 0x000c00b2 },
    { 0x00010033, 0x000200c5 },
    { 0x00010034, 0x000200c4 },
};

static void set_usage(parsed_inputs_t& inputs, uint8_t report_id, uint32_t usage, const usage_def_t& usage_def) {
    packed_input_t* input = inputs.get(report_id, usage);
    if (input != NULL) {
        *input = pack_input(usage, report_id, usage_def);
    }
}

static void set_tlc(parsed_inputs_t& inputs, uint8_t report_id, uint32_t usage, uint8_t tlc) {
    packed_input_t* input = inputs.get(report_id, usage);
    if (input != NULL) {
        input->tlc = tlc;
    }
}

static void set_absolute(parsed_inputs_t& inputs, uint8_t report_id, uint32_t usage) {
    packed_input_t* input = inputs.get(report_id, usage);
    if (input != NULL) {
        input->flags &= ~DEVICE_INPUT_RELATIVE;
    }
}

// Each { normalized, original } usage in the report: the normalized one becomes what the
// original was (nothing there if it wasn't, but it's still added), and the original
// is gone. Each usage is in a mapping at most once on each side.
static void gamepad_normalize(parsed_inputs_t& inputs, uint8_t report_id, const uint32_t mapping[][2], uint16_t nentries) {
    auto original_index = [&](uint32_t usage) -> int {
        for (uint16_t i = 0; i < nentries; i++) {
            if (mapping[i][1] == usage) {
                return i;
            }
        }
        return -1;
    };
    auto is_normalized = [&](uint32_t usage) {
        for (uint16_t i = 0; i < nentries; i++) {
            if (mapping[i][0] == usage) {
                return true;
            }
        }
        return false;
    };
    // what's there under a normalized usage is replaced
    for (uint16_t i = 0; i < inputs.n;) {
        packed_input_t& input = inputs.items[i];
        if ((input.report_id == report_id) && is_normalized(input.usage) && (original_index(input.usage) < 0)) {
            inputs.erase(&input);
        } else {
            i++;
        }
    }
    uint32_t found = 0;
    static_assert(sizeof(found) * 8 >= sizeof(stadia_mapping) / sizeof(stadia_mapping[0]));
    for (auto& input : inputs) {
        int i = (input.report_id == report_id) ? original_index(input.usage) : -1;
        if (i >= 0) {
            input = pack_input(mapping[i][0], report_id, unpack_input(input));
            found |= 1u << i;
        }
    }
    for (uint16_t i = 0; i < nentries; i++) {
        if (!(found & (1u << i))) {
            set_usage(inputs, report_id, mapping[i][0], usage_def_t{});
        }
    }
}

void apply_quirks(uint16_t vendor_id, uint16_t product_id, parsed_inputs_t& inputs, const uint8_t* report_descriptor, int len, uint8_t itf_num) {
    // Button Fn1 is described as a constant (padding) in the descriptor.
    // We add it as button 6.
    if (vendor_id == VENDOR_ID_ELECOM &&
        (product_id == PRODUCT_ID_ELECOM_M_XT3URBK ||
            product_id == PRODUCT_ID_ELECOM_M_XT3DRBK ||
            product_id == PRODUCT_ID_ELECOM_M_XT4DRBK) &&
        len == sizeof(elecom_huge_descriptor) &&
        !memcmp(report_descriptor, elecom_huge_descriptor, len)) {
        set_usage(inputs, 1, 0x00090006, (usage_def_t){
            .report_id = 1,
            .size = 1,
            .bitpos = 5,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_tlc(inputs, 1, 0x00090006, intern_tlc(0x00010002));  // Mouse
    }

    // Buttons Fn1, Fn2, Fn3 are described as constants (padding) in the descriptor.
    // We add them as buttons 6, 7, 8.
    if (vendor_id == VENDOR_ID_ELECOM &&
        (((product_id == PRODUCT_ID_ELECOM_M_DT1URBK ||
              product_id == PRODUCT_ID_ELECOM_M_DT1DRBK ||
              product_id == PRODUCT_ID_ELECOM_M_HT1URBK ||
              product_id == PRODUCT_ID_ELECOM_M_HT1URBK_019B ||
              product_id == PRODUCT_ID_ELECOM_M_HT1DRBK_010D) &&
             len == sizeof(elecom_huge_descriptor) &&
             !memcmp(report_descriptor, elecom_huge_descriptor, len)) ||
            (product_id == PRODUCT_ID_ELECOM_M_HT1MRBK_01AA &&
                len == sizeof(elecom_huge_plus_01aa_descriptor) &&
                !memcmp(report_descriptor, elecom_huge_plus_01aa_descriptor, len)) ||
            (product_id == PRODUCT_ID_ELECOM_M_HT1MRBK_01AB &&
                len == sizeof(elecom_huge_plus_01ab_descriptor) &&
                !memcmp(report_descriptor, elecom_huge_plus_01ab_descriptor, len)))) {
        set_usage(inputs, 1, 0x00090006, (usage_def_t){
            .report_id = 1,
            .size = 1,
            .bitpos = 5,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 1, 0x00090007, (usage_def_t){
            .report_id = 1,
            .size = 1,
            .bitpos = 6,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 1, 0x00090008, (usage_def_t){
            .report_id = 1,
            .size = 1,
            .bitpos = 7,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_tlc(inputs, 1, 0x00090006, intern_tlc(0x00010002));  // Mouse
        set_tlc(inputs, 1, 0x00090007, intern_tlc(0x00010002));  // Mouse
        set_tlc(inputs, 1, 0x00090008, intern_tlc(0x00010002));  // Mouse
    }

    // Buttons Fn1, Fn2, Fn3 don't work because Usage Maximum=5 when it should be 8
    if (vendor_id == VENDOR_ID_ELECOM &&
        product_id == PRODUCT_ID_ELECOM_M_HT1DRBK_011C &&
        len == sizeof(elecom_huge_descriptor2) &&
        !memcmp(report_descriptor, elecom_huge_descriptor2, len)) {
        set_usage(inputs, 1, 0x00090006, (usage_def_t){
            .report_id = 1,
            .size = 1,
            .bitpos = 5,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 1, 0x00090007, (usage_def_t){
            .report_id = 1,
            .size = 1,
            .bitpos = 6,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 1, 0x00090008, (usage_def_t){
            .report_id = 1,
            .size = 1,
            .bitpos = 7,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_tlc(inputs, 1, 0x00090006, intern_tlc(0x00010002));  // Mouse
        set_tlc(inputs, 1, 0x00090007, intern_tlc(0x00010002));  // Mouse
        set_tlc(inputs, 1, 0x00090008, intern_tlc(0x00010002));  // Mouse
    }

    // Top left and top right buttons use vendor-specific usages.
    // They can be remapped as is, but we also add them as buttons 3 and 4.
    if (vendor_id == VENDOR_ID_KENSINGTON &&
        product_id == PRODUCT_ID_KENSINGTON_SLIMBLADE &&
        len == sizeof(kensington_slimblade_descriptor) &&
        !memcmp(report_descriptor, kensington_slimblade_descriptor, len)) {
        set_usage(inputs, 0, 0x00090003, (usage_def_t){
            .report_id = 0,
            .size = 1,
            .bitpos = 32,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 0, 0x00090004, (usage_def_t){
            .report_id = 0,
            .size = 1,
            .bitpos = 33,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_tlc(inputs, 0, 0x00090003, intern_tlc(0x00010002));  // Mouse
        set_tlc(inputs, 0, 0x00090004, intern_tlc(0x00010002));  // Mouse
    }

    // Buttons 2-4 don't work because Usage Maximum=1 when it should be 4
    if (vendor_id == VENDOR_ID_CH_PRODUCTS &&
        product_id == PRODUCT_ID_CH_PRODUCTS_DT225 &&
        len == sizeof(ch_products_dt225_descriptor) &&
        !memcmp(report_descriptor, ch_products_dt225_descriptor, len)) {
        set_usage(inputs, 0, 0x00090002, (usage_def_t){
            .report_id = 0,
            .size = 1,
            .bitpos = 1,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 0, 0x00090003, (usage_def_t){
            .report_id = 0,
            .size = 1,
            .bitpos = 2,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 0, 0x00090004, (usage_def_t){
            .report_id = 0,
            .size = 1,
            .bitpos = 3,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_tlc(inputs, 0, 0x00090002, intern_tlc(0x00010002));  // Mouse
        set_tlc(inputs, 0, 0x00090003, intern_tlc(0x00010002));  // Mouse
        set_tlc(inputs, 0, 0x00090004, intern_tlc(0x00010002));  // Mouse
    }

    // SpaceMouse says its usages are relative, but they're not.
    if ((vendor_id == VENDOR_ID_3DCONNEXION &&
            ((product_id == PRODUCT_ID_3DCONNEXION_SPACEMOUSE_COMPACT &&
                 len == sizeof(spacemouse_compact_descriptor) &&
                 !memcmp(report_descriptor, spacemouse_compact_descriptor, len)) ||
                (product_id == PRODUCT_ID_3DCONNEXION_SPACEMOUSE_PRO &&
                    len == sizeof(spacemouse_pro_descriptor) &&
                    !memcmp(report_descriptor, spacemouse_pro_descriptor, len)))) ||
        (vendor_id == VENDOR_ID_LOGITECH &&
            product_id == PRODUCT_ID_3DCONNEXION_SPACEPILOT &&
            len == sizeof(spacepilot_descriptor) &&
            !memcmp(report_descriptor, spacepilot_descriptor, len))) {
        set_absolute(inputs, 1, 0x00010030);
        set_absolute(inputs, 1, 0x00010031);
        set_absolute(inputs, 1, 0x00010032);
        set_absolute(inputs, 2, 0x00010033);
        set_absolute(inputs, 2, 0x00010034);
        set_absolute(inputs, 2, 0x00010035);
    }

    if ((vendor_id == VENDOR_ID_VALVE) &&
        ((product_id == PRODUCT_ID_VALVE_STEAM_CONTROLLER) ||
            (product_id == PRODUCT_ID_VALVE_STEAM_CONTROLLER_PUCK) ||
            (product_id == PRODUCT_ID_VALVE_STEAM_CONTROLLER_BLUETOOTH))) {
        inputs.clear();
        set_usage(inputs, 66, 0x00090002, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 8,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x00090003, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 9,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x00090001, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 10,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x00090004, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 11,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x00090005, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 27,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x00090006, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 17,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x00090007, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 35,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x00090008, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 31,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x00090009, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 22,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x0009000a, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 14,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x0009000d, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 24,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x0009000e, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 12,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x0009000b, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 23,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x0009000c, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 13,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x0009000f, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 25,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x00090010, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 15,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x00090011, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 26,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x00090012, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 16,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x00090013, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 32,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x00090014, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 28,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x00090015, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 37,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x00090016, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 36,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x00090017, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 33,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x00090018, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 29,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x00090019, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 34,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x0009001a, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 30,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0xfff90001, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 20,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0xfff90002, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 19,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0xfff90003, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 21,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0xfff90004, (usage_def_t){
            .report_id = 66,
            .size = 1,
            .bitpos = 18,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 66, 0x00010030, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 72,
            .is_relative = false,
            .logical_minimum = -32767,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 66, 0x00010031, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 88,
            .is_relative = false,
            .logical_minimum = 32767,  // sic
            .logical_maximum = -32767,
        });
        set_usage(inputs, 66, 0x00010032, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 104,
            .is_relative = false,
            .logical_minimum = -32767,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 66, 0x00010035, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 120,
            .is_relative = false,
            .logical_minimum = 32767,  // sic
            .logical_maximum = -32767,
        });
        set_usage(inputs, 66, 0x00010033, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 40,
            .is_relative = false,
            .logical_minimum = 0,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 66, 0x00010034, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 56,
            .is_relative = false,
            .logical_minimum = 0,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 66, 0xfffb0001, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 136,
            .is_relative = false,
            .logical_minimum = -32767,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 66, 0xfffb0002, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 152,
            .is_relative = false,
            .logical_minimum = -32767,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 66, 0xfffb0003, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 168,
            .is_relative = false,
            .logical_minimum = 0,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 66, 0xfffb0004, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 184,
            .is_relative = false,
            .logical_minimum = -32767,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 66, 0xfffb0005, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 200,
            .is_relative = false,
            .logical_minimum = -32767,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 66, 0xfffb0006, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 216,
            .is_relative = false,
            .logical_minimum = 0,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 66, 0x00200453, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 264,
            .is_relative = false,
            .logical_minimum = -32768,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 66, 0x00200454, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 280,
            .is_relative = false,
            .logical_minimum = -32768,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 66, 0x00200455, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 296,
            .is_relative = false,
            .logical_minimum = -32768,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 66, 0x00200457, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 312,
            .is_relative = false,
            .logical_minimum = -32768,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 66, 0x00200458, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 328,
            .is_relative = false,
            .logical_minimum = -32768,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 66, 0x00200459, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 344,
            .is_relative = false,
            .logical_minimum = -32768,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 66, 0x0001004c, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 360,
            .is_relative = false,
            .logical_minimum = -32768,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 66, 0x00010049, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 376,
            .is_relative = false,
            .logical_minimum = -32768,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 66, 0x0001004a, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 392,
            .is_relative = false,
            .logical_minimum = -32768,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 66, 0x0001004b, (usage_def_t){
            .report_id = 66,
            .size = 16,
            .bitpos = 408,
            .is_relative = false,
            .logical_minimum = -32768,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 69, 0x00090002, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 8,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x00090003, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 9,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x00090001, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 10,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x00090004, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 11,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x00090005, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 27,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x00090006, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 17,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x00090007, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 35,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x00090008, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 31,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x00090009, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 22,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x0009000a, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 14,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x0009000d, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 24,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x0009000e, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 12,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x0009000b, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 23,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x0009000c, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 13,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x0009000f, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 25,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x00090010, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 15,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x00090011, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 26,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x00090012, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 16,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x00090013, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 32,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x00090014, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 28,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x00090015, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 37,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x00090016, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 36,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x00090017, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 33,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x00090018, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 29,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x00090019, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 34,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x0009001a, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 30,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0xfff90001, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 20,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0xfff90002, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 19,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0xfff90003, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 21,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0xfff90004, (usage_def_t){
            .report_id = 69,
            .size = 1,
            .bitpos = 18,
            .is_relative = false,
            .logical_minimum = 0,
        });
        set_usage(inputs, 69, 0x00010030, (usage_def_t){
            .report_id = 69,
            .size = 16,
            .bitpos = 72,
            .is_relative = false,
            .logical_minimum = -32767,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 69, 0x00010031, (usage_def_t){
            .report_id = 69,
            .size = 16,
            .bitpos = 88,
            .is_relative = false,
            .logical_minimum = 32767,  // sic
            .logical_maximum = -32767,
        });
        set_usage(inputs, 69, 0x00010032, (usage_def_t){
            .report_id = 69,
            .size = 16,
            .bitpos = 104,
            .is_relative = false,
            .logical_minimum = -32767,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 69, 0x00010035, (usage_def_t){
            .report_id = 69,
            .size = 16,
            .bitpos = 120,
            .is_relative = false,
            .logical_minimum = 32767,  // sic
            .logical_maximum = -32767,
        });
        set_usage(inputs, 69, 0x00010033, (usage_def_t){
            .report_id = 69,
            .size = 16,
            .bitpos = 40,
            .is_relative = false,
            .logical_minimum = 0,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 69, 0x00010034, (usage_def_t){
            .report_id = 69,
            .size = 16,
            .bitpos = 56,
            .is_relative = false,
            .logical_minimum = 0,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 69, 0xfffb0001, (usage_def_t){
            .report_id = 69,
            .size = 16,
            .bitpos = 136,
            .is_relative = false,
            .logical_minimum = -32767,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 69, 0xfffb0002, (usage_def_t){
            .report_id = 69,
            .size = 16,
            .bitpos = 152,
            .is_relative = false,
            .logical_minimum = -32767,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 69, 0xfffb0003, (usage_def_t){
            .report_id = 69,
            .size = 16,
            .bitpos = 168,
            .is_relative = false,
            .logical_minimum = 0,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 69, 0xfffb0004, (usage_def_t){
            .report_id = 69,
            .size = 16,
            .bitpos = 184,
            .is_relative = false,
            .logical_minimum = -32767,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 69, 0xfffb0005, (usage_def_t){
            .report_id = 69,
            .size = 16,
            .bitpos = 200,
            .is_relative = false,
            .logical_minimum = -32767,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 69, 0xfffb0006, (usage_def_t){
            .report_id = 69,
            .size = 16,
            .bitpos = 216,
            .is_relative = false,
            .logical_minimum = 0,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 69, 0x00200453, (usage_def_t){
            .report_id = 69,
            .size = 16,
            .bitpos = 264,
            .is_relative = false,
            .logical_minimum = -32768,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 69, 0x00200454, (usage_def_t){
            .report_id = 69,
            .size = 16,
            .bitpos = 280,
            .is_relative = false,
            .logical_minimum = -32768,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 69, 0x00200455, (usage_def_t){
            .report_id = 69,
            .size = 16,
            .bitpos = 296,
            .is_relative = false,
            .logical_minimum = -32768,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 69, 0x00200457, (usage_def_t){
            .report_id = 69,
            .size = 16,
            .bitpos = 312,
            .is_relative = false,
            .logical_minimum = -32768,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 69, 0x00200458, (usage_def_t){
            .report_id = 69,
            .size = 16,
            .bitpos = 328,
            .is_relative = false,
            .logical_minimum = -32768,
            .logical_maximum = 32767,
        });
        set_usage(inputs, 69, 0x00200459, (usage_def_t){
            .report_id = 69,
            .size = 16,
            .bitpos = 344,
            .is_relative = false,
            .logical_minimum = -32768,
            .logical_maximum = 32767,
        });
        // Reports 66 and 69 are the controller's gamepad state (vendor-defined in the
        // descriptor, hence the quirk), so everything in them belongs to a gamepad.
        for (auto& input : inputs) {
            if ((input.report_id == 66) || (input.report_id == 69)) {
                input.tlc = intern_tlc(0x00010005);  // Game Pad
            }
        }
    }

    // apply user-defined quirks
    my_mutex_enter(MutexId::QUIRKS);
    for (uint16_t i = 0; i < quirks.size(); i++) {
        tlc_quirk_t* quirk = &quirks[i];
        if (((quirk->vendor_id == vendor_id) && (quirk->product_id == product_id) && (quirk->interface == itf_num)) ||
            ((quirk->vendor_id == 0) && (quirk->product_id == 0))) {
            uint8_t quirk_size = quirk->size_flags & QUIRK_SIZE_MASK;
            if (quirk_size != 0) {
                set_usage(inputs, quirk->report_id, quirk->usage, (usage_def_t){
                    .report_id = quirk->report_id,
                    .size = quirk_size,
                    .bitpos = quirk->bitpos,
                    .is_relative = (quirk->size_flags & QUIRK_FLAG_RELATIVE_MASK) != 0,
                    .tlc = quirk->tlc,
                    .logical_minimum = ((quirk->size_flags & QUIRK_FLAG_SIGNED_MASK) != 0) ? -1 : 0,
                });
            } else {
                // Without a collection it's removed whichever one it's in.
                packed_input_t* found = inputs.find(quirk->report_id, quirk->usage);
                if ((found != NULL) && ((quirk->tlc == 0) || (quirk->tlc == found->tlc))) {
                    inputs.erase(found);
                }
            }
        }
    }
    my_mutex_exit(MutexId::QUIRKS);

    if (normalize_gamepad_inputs) {
        if (vendor_id == VENDOR_ID_GOOGLE &&
            product_id == PRODUCT_ID_GOOGLE_STADIA_CONTROLLER) {
            gamepad_normalize(inputs, 3, stadia_mapping, sizeof(stadia_mapping) / sizeof(stadia_mapping[0]));
        }
        if (vendor_id == VENDOR_ID_MICROSOFT &&
            product_id == PRODUCT_ID_MICROSOFT_XBOX_WIRELESS_CONTROLLER) {
            gamepad_normalize(inputs, 32, xbox_mapping32, sizeof(xbox_mapping32) / sizeof(xbox_mapping32[0]));
            gamepad_normalize(inputs, 7, xbox_mapping7, sizeof(xbox_mapping7) / sizeof(xbox_mapping7[0]));
        }
        if ((vendor_id == VENDOR_ID_MICROSOFT) &&
            ((product_id == PRODUCT_ID_MICROSOFT_XBOX_WIRELESS_CONTROLLER_BLUETOOTH) ||
                (product_id == PRODUCT_ID_MICROSOFT_XBOX_ADAPTIVE_CONTROLLER_BLUETOOTH))) {
            gamepad_normalize(inputs, 1, xbox_bluetooth_mapping, sizeof(xbox_bluetooth_mapping) / sizeof(xbox_bluetooth_mapping[0]));
        }
    }
}
