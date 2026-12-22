#include "types.h"
#include "loadcore.h"
#include "sifrpc.h"
#include "stdio.h"
#include "sysclib.h"
#include "thbase.h"
#include "thsemap.h"
#include "usbd.h"
#include "usbd_macro.h"
#include "ds34common.h"

IRX_ID("xboxusb", 1, 3);

#define XBOXUSB_BIND_RPC_ID 0x18E38791
#define XBOXUSB_GET_RAW     1
#define XBOXUSB_GET_DATA    2

#define XBOX_VENDOR_MICROSOFT 0x045E
#define XBOXUSB_STATE_CONNECTED  0x01
#define XBOXUSB_STATE_CONFIGURED 0x02
#define XBOXUSB_STATE_RUNNING    0x04
#define XBOXUSB_STATE_INIT_SENT  0x08

#define XBOX_PROTO_NONE 0
#define XBOX_PROTO_ONE  1
#define XBOX_PROTO_360  2
#define XBOX_PROTO_360W 3

#define RAW_REPORT_SIZE 64
#define RPC_REPORT_SIZE 72
#define XBOXUSB_INPUT_PACKET 0x20

typedef struct xboxusb_device
{
    int devId;
    int sema;
    int transferSema;
    int cmdSema;
    int controlEndp;
    int interruptEndp;
    int interruptOutEndp;
    u16 vid;
    u16 pid;
    u8 status;
    u8 proto;
    u8 epIn;
    u8 epOut;
    u8 packetSize;
    u8 reportLen;
    u8 seq;
    u8 report[RAW_REPORT_SIZE];
    struct ds2report ds2;
} xboxusb_device;

static xboxusb_device xboxpad;
static u8 usb_buf[RAW_REPORT_SIZE + 32] __attribute((aligned(4))) = {0};
static u8 cmd_buf[RAW_REPORT_SIZE + 32] __attribute((aligned(4))) = {0};
static volatile int usb_result = 1;
static volatile int usb_bytes = 0;
static volatile int cmd_result = 1;
static int rpc_buf[RPC_REPORT_SIZE] __attribute((aligned(16)));

static const u8 xboxone_power_on[] = {0x05, 0x20, 0x00, 0x01, 0x00};
static const u8 xboxone_s_init[] = {0x05, 0x20, 0x00, 0x0F, 0x06};
static const u8 xboxone_led_on[] = {0x0A, 0x20, 0x00, 0x03, 0x00, 0x01, 0x14};
static const u8 xboxone_auth_done[] = {0x06, 0x20, 0x00, 0x02, 0x01, 0x00};
static const u8 xbox360_led_p1[] = {0x01, 0x03, 0x06};
static const u8 xbox360w_presence[] = {0x08, 0x00, 0x0F, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
static const u8 xbox360w_led_p1[] = {0x00, 0x00, 0x08, 0x46, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

static int usb_probe(int devId);
static int usb_connect(int devId);
static int usb_disconnect(int devId);
static void xboxusb_reset_ds2(void);
static void usb_release(void);
static void usb_config_set(int result, int count, void *arg);
static void usb_data_cb(int resultCode, int bytes, void *arg);
static void usb_cmd_cb(int resultCode, int bytes, void *arg);
static int xboxusb_wait_sema_timeout(int sema, int maxWaitMs);
static int xboxusb_send_raw_packet(const u8 *data, int len, int setSeq);
static void xboxusb_send_init(void);
static void xboxusb_poll_thread(void *arg);
static int xboxusb_is_input_packet(const u8 *in, int len);
static int xboxusb_axis_to_ds2(u8 low, u8 high);
static void xboxusb_translate_input(const u8 *in, int len, struct ds2report *out);
static void xboxusb_get_raw(char *dst, int size);
static void xboxusb_get_data(char *dst, int size);

static UsbDriver usb_driver = {NULL, NULL, "xboxusb", usb_probe, usb_connect, usb_disconnect};

static void xboxusb_memset(void *dst, int value, int size)
{
    u8 *out = dst;
    int i;

    for (i = 0; i < size; i++)
        out[i] = value;
}

static void xboxusb_memcpy(void *dst, const void *src, int size)
{
    u8 *out = dst;
    const u8 *in = src;
    int i;

    for (i = 0; i < size; i++)
        out[i] = in[i];
}

static u8 xboxusb_detect_interface(UsbDeviceDescriptor *device, UsbConfigDescriptor *config, const u8 **outIntfPos)
{
    const u8 *cur;
    const u8 *end;
    const u8 *fallbackVendorIntf = NULL;
    u16 totalLen;

    if (outIntfPos != NULL)
        *outIntfPos = NULL;

    if (device == NULL || config == NULL)
        return XBOX_PROTO_NONE;

    cur = (const u8 *)config;
    // Read wTotalLength byte-by-byte to avoid unaligned halfword loads on IOP MIPS R3000A
    totalLen = (u16)cur[2] | ((u16)cur[3] << 8);
    if (totalLen < sizeof(UsbConfigDescriptor) || totalLen > 1024)
        return XBOX_PROTO_NONE;

    end = cur + totalLen;

    while (cur + 2 <= end) {
        u8 dLen = cur[0];
        u8 dType = cur[1];

        if (dLen < 2 || cur + dLen > end)
            break;

        if (dType == USB_DT_INTERFACE && dLen >= 9) {
            u8 iClass = cur[5];
            u8 iSubClass = cur[6];
            u8 iProto = cur[7];

            // Standard XInput / Xbox 360 wired and 2.4GHz wireless dongles
            if (iClass == 0xFF && iSubClass == 0x5D && iProto == 0x01) {
                if (outIntfPos != NULL)
                    *outIntfPos = cur;
                return XBOX_PROTO_360;
            }
            // Xbox 360 Wireless Receiver (official & clones)
            if (iClass == 0xFF && iSubClass == 0x5D && iProto == 0x81) {
                if (outIntfPos != NULL)
                    *outIntfPos = cur;
                return XBOX_PROTO_360W;
            }
            // Xbox One / Series X|S GIP
            if (iClass == 0xFF && iSubClass == 0x47 && iProto == 0xD0) {
                if (outIntfPos != NULL)
                    *outIntfPos = cur;
                return XBOX_PROTO_ONE;
            }
            if (device->idVendor == XBOX_VENDOR_MICROSOFT && iClass == 0xFF && fallbackVendorIntf == NULL) {
                fallbackVendorIntf = cur;
            }
        }

        cur += dLen;
    }

    if (device->idVendor == XBOX_VENDOR_MICROSOFT) {
        if (outIntfPos != NULL)
            *outIntfPos = fallbackVendorIntf;
        if (device->idProduct == 0x0719 || device->idProduct == 0x0291 || device->idProduct == 0x02A9)
            return XBOX_PROTO_360W;
        if (device->idProduct == 0x028E || device->idProduct == 0x028F)
            return XBOX_PROTO_360;
        if (fallbackVendorIntf != NULL)
            return XBOX_PROTO_ONE;
    }

    return XBOX_PROTO_NONE;
}

static int usb_probe(int devId)
{
    UsbDeviceDescriptor *device;
    UsbConfigDescriptor *config;

    device = (UsbDeviceDescriptor *)UsbGetDeviceStaticDescriptor(devId, NULL, USB_DT_DEVICE);
    if (device == NULL)
        return 0;

    config = (UsbConfigDescriptor *)UsbGetDeviceStaticDescriptor(devId, device, USB_DT_CONFIG);
    if (config == NULL)
        return device->idVendor == XBOX_VENDOR_MICROSOFT;

    return xboxusb_detect_interface(device, config, NULL) != XBOX_PROTO_NONE;
}

static int usb_connect(int devId)
{
    UsbDeviceDescriptor *device;
    UsbConfigDescriptor *config;
    const u8 *intfPos = NULL;
    const u8 *cur;
    const u8 *end;
    u16 totalLen;
    u8 proto;

    device = (UsbDeviceDescriptor *)UsbGetDeviceStaticDescriptor(devId, NULL, USB_DT_DEVICE);
    config = (UsbConfigDescriptor *)UsbGetDeviceStaticDescriptor(devId, device, USB_DT_CONFIG);
    if (device == NULL || config == NULL)
        return 1;

    proto = xboxusb_detect_interface(device, config, &intfPos);
    if (proto == XBOX_PROTO_NONE)
        return 1;

    WaitSema(xboxpad.sema);
    usb_release();
    xboxusb_reset_ds2();

    xboxpad.devId = devId;
    xboxpad.vid = device->idVendor;
    xboxpad.pid = device->idProduct;
    xboxpad.proto = proto;
    xboxpad.status = XBOXUSB_STATE_CONNECTED;
    xboxpad.controlEndp = UsbOpenEndpoint(devId, NULL);

    cur = (const u8 *)config;
    totalLen = (u16)cur[2] | ((u16)cur[3] << 8);
    end = cur + totalLen;
    cur = intfPos != NULL ? (intfPos + intfPos[0]) : (cur + cur[0]);

    while (cur + 2 <= end) {
        u8 dLen = cur[0];
        u8 dType = cur[1];

        if (dLen < 2 || cur + dLen > end)
            break;

        if (dType == USB_DT_INTERFACE) {
            if (intfPos != NULL)
                break;
        } else if (dType == USB_DT_ENDPOINT && dLen >= 7) {
            u8 epAddr = cur[2];
            u8 epAttr = cur[3];
            u16 maxPkt = (u16)cur[4] | ((u16)cur[5] << 8);
            if ((epAttr & 0x03) == USB_ENDPOINT_XFER_INT) {
                if ((epAddr & USB_ENDPOINT_DIR_MASK) == USB_DIR_IN && xboxpad.interruptEndp < 0) {
                    xboxpad.interruptEndp = UsbOpenEndpointAligned(devId, (UsbEndpointDescriptor *)cur);
                    xboxpad.epIn = epAddr;
                    xboxpad.packetSize = (maxPkt > 0 && maxPkt <= RAW_REPORT_SIZE) ? (u8)maxPkt : RAW_REPORT_SIZE;
                } else if ((epAddr & USB_ENDPOINT_DIR_MASK) == USB_DIR_OUT && xboxpad.interruptOutEndp < 0) {
                    xboxpad.interruptOutEndp = UsbOpenEndpointAligned(devId, (UsbEndpointDescriptor *)cur);
                    xboxpad.epOut = epAddr;
                }
            }
        }

        cur += dLen;
    }

    if (xboxpad.interruptEndp < 0) {
        usb_release();
        SignalSema(xboxpad.sema);
        return 1;
    }

    if (xboxpad.controlEndp >= 0)
        UsbSetDeviceConfiguration(xboxpad.controlEndp, config->bConfigurationValue, usb_config_set, NULL);

    SignalSema(xboxpad.sema);
    return 0;
}

static int usb_disconnect(int devId)
{
    WaitSema(xboxpad.sema);

    if (xboxpad.devId == devId)
        usb_release();

    SignalSema(xboxpad.sema);
    return 0;
}

static void xboxusb_reset_ds2(void)
{
    xboxpad.ds2.nButtonState = 0xFFFF;
    xboxpad.ds2.RightStickX = 0x7F;
    xboxpad.ds2.RightStickY = 0x7F;
    xboxpad.ds2.LeftStickX = 0x7F;
    xboxpad.ds2.LeftStickY = 0x7F;
    xboxpad.ds2.PressureRight = 0;
    xboxpad.ds2.PressureLeft = 0;
    xboxpad.ds2.PressureUp = 0;
    xboxpad.ds2.PressureDown = 0;
    xboxpad.ds2.PressureTriangle = 0;
    xboxpad.ds2.PressureCircle = 0;
    xboxpad.ds2.PressureCross = 0;
    xboxpad.ds2.PressureSquare = 0;
    xboxpad.ds2.PressureL1 = 0;
    xboxpad.ds2.PressureR1 = 0;
    xboxpad.ds2.PressureL2 = 0;
    xboxpad.ds2.PressureR2 = 0;
}

static void usb_release(void)
{
    if (xboxpad.interruptEndp >= 0)
        UsbCloseEndpoint(xboxpad.interruptEndp);
    if (xboxpad.interruptOutEndp >= 0)
        UsbCloseEndpoint(xboxpad.interruptOutEndp);
    if (xboxpad.controlEndp >= 0)
        UsbCloseEndpoint(xboxpad.controlEndp);

    xboxpad.devId = -1;
    xboxpad.controlEndp = -1;
    xboxpad.interruptEndp = -1;
    xboxpad.interruptOutEndp = -1;
    xboxpad.vid = 0;
    xboxpad.pid = 0;
    xboxpad.status = 0;
    xboxpad.proto = XBOX_PROTO_NONE;
    xboxpad.epIn = 0;
    xboxpad.epOut = 0;
    xboxpad.packetSize = 0;
    xboxpad.reportLen = 0;
    xboxpad.seq = 0;
    xboxusb_memset(xboxpad.report, 0, sizeof(xboxpad.report));
    xboxusb_reset_ds2();
}

static void usb_config_set(int result, int count, void *arg)
{
    if (result == USB_RC_OK)
        xboxpad.status |= XBOXUSB_STATE_CONFIGURED | XBOXUSB_STATE_RUNNING;
}

static void usb_data_cb(int resultCode, int bytes, void *arg)
{
    usb_result = resultCode;
    usb_bytes = bytes;
    SignalSema(xboxpad.transferSema);
}

static void usb_cmd_cb(int resultCode, int bytes, void *arg)
{
    cmd_result = resultCode;
    SignalSema(xboxpad.cmdSema);
}

static int xboxusb_wait_sema_timeout(int sema, int maxWaitMs)
{
    int elapsed = 0;

    while (elapsed < maxWaitMs) {
        if (PollSema(sema) == 0)
            return 1;
        DelayThread(2000);
        elapsed += 2;
    }

    return 0;
}

static int xboxusb_send_raw_packet(const u8 *data, int len, int setSeq)
{
    int ret;

    if (xboxpad.interruptOutEndp < 0 || len <= 0 || len > RAW_REPORT_SIZE)
        return 0;

    while (PollSema(xboxpad.cmdSema) == 0)
        ;

    xboxusb_memset(cmd_buf, 0, sizeof(cmd_buf));
    xboxusb_memcpy(cmd_buf, data, len);
    if (setSeq && len > 2)
        cmd_buf[2] = xboxpad.seq++;

    cmd_result = 1;
    ret = UsbInterruptTransfer(xboxpad.interruptOutEndp, cmd_buf, len, usb_cmd_cb, NULL);
    if (ret != USB_RC_OK)
        return 0;

    if (!xboxusb_wait_sema_timeout(xboxpad.cmdSema, 120))
        return 0;

    return cmd_result == USB_RC_OK;
}

static void xboxusb_send_init(void)
{
    if ((xboxpad.status & XBOXUSB_STATE_CONFIGURED) == 0 || (xboxpad.status & XBOXUSB_STATE_INIT_SENT))
        return;

    // Mark init sent BEFORE sending so we never loop-retry init if a dongle ignores OUT packets
    xboxpad.status |= XBOXUSB_STATE_INIT_SENT;

    if (xboxpad.proto == XBOX_PROTO_ONE) {
        xboxusb_send_raw_packet(xboxone_power_on, sizeof(xboxone_power_on), 1);
        if (xboxpad.vid == 0x045E && xboxpad.pid == 0x02EA)
            xboxusb_send_raw_packet(xboxone_s_init, sizeof(xboxone_s_init), 1);
        xboxusb_send_raw_packet(xboxone_led_on, sizeof(xboxone_led_on), 1);
        xboxusb_send_raw_packet(xboxone_auth_done, sizeof(xboxone_auth_done), 1);
    } else if (xboxpad.proto == XBOX_PROTO_360) {
        xboxusb_send_raw_packet(xbox360_led_p1, sizeof(xbox360_led_p1), 0);
    } else if (xboxpad.proto == XBOX_PROTO_360W) {
        xboxusb_send_raw_packet(xbox360w_presence, sizeof(xbox360w_presence), 0);
        xboxusb_send_raw_packet(xbox360w_led_p1, sizeof(xbox360w_led_p1), 0);
    }
}

static void xboxusb_poll_thread(void *arg)
{
    int ret;

    while (1) {
        if (xboxpad.interruptEndp >= 0 && (xboxpad.status & XBOXUSB_STATE_CONFIGURED)) {
            int reqLen;
            xboxusb_send_init();

            while (PollSema(xboxpad.transferSema) == 0)
                ;

            reqLen = (xboxpad.packetSize > 0 && xboxpad.packetSize <= RAW_REPORT_SIZE) ? xboxpad.packetSize : RAW_REPORT_SIZE;
            xboxusb_memset(usb_buf, 0, reqLen);
            usb_result = 1;
            usb_bytes = 0;

            ret = UsbInterruptTransfer(xboxpad.interruptEndp, usb_buf, reqLen, usb_data_cb, NULL);
            if (ret == USB_RC_OK) {
                if (xboxusb_wait_sema_timeout(xboxpad.transferSema, 250)) {
                    if (usb_result == USB_RC_OK) {
                        int gotLen = (usb_bytes > 0 && usb_bytes <= RAW_REPORT_SIZE) ? usb_bytes : reqLen;

                        if (xboxpad.proto == XBOX_PROTO_360W && gotLen >= 2 && (usb_buf[0] & 0x08)) {
                            if (usb_buf[1] & 0x80)
                                xboxusb_send_raw_packet(xbox360w_led_p1, sizeof(xbox360w_led_p1), 0);
                            else {
                                WaitSema(xboxpad.sema);
                                xboxusb_reset_ds2();
                                SignalSema(xboxpad.sema);
                            }
                        } else if (xboxusb_is_input_packet(usb_buf, gotLen)) {
                            WaitSema(xboxpad.sema);
                            xboxpad.reportLen = (u8)gotLen;
                            xboxusb_memset(xboxpad.report, 0, sizeof(xboxpad.report));
                            xboxusb_memcpy(xboxpad.report, usb_buf, gotLen);
                            xboxusb_translate_input(xboxpad.report, gotLen, &xboxpad.ds2);
                            SignalSema(xboxpad.sema);
                        }
                        DelayThread(8000);
                    } else {
                        // Back off on USB error / STALL so IOP is never starved
                        DelayThread(40000);
                    }
                } else {
                    DelayThread(16000);
                }
            } else {
                DelayThread(40000);
            }
        } else {
            DelayThread(20000);
        }
    }
}

static int xboxusb_is_input_packet(const u8 *in, int len)
{
    if (len < 14)
        return 0;

    if (xboxpad.proto == XBOX_PROTO_ONE)
        return in[0] == XBOXUSB_INPUT_PACKET && len >= 18;

    if (xboxpad.proto == XBOX_PROTO_360W)
        return (in[0] & 0x08) == 0 && in[1] == 0x01 && len >= 18;

    // XBOX_PROTO_360 / standard XInput (0x00 0x14 20-byte report)
    if (in[0] == 0x00 && in[1] == 0x14)
        return 1;

    // Fallback: some dongles send Xbox One GIP packets even on vendor interface
    if (in[0] == XBOXUSB_INPUT_PACKET && len >= 18)
        return 1;

    return 0;
}

static int xboxusb_axis_to_ds2(u8 low, u8 high)
{
    int value = (short)((high << 8) | low);

    if (value > -10000 && value < 10000)
        value = 0;

    value = (value >> 8) + 128;
    if (value < 0)
        value = 0;
    if (value > 255)
        value = 255;

    return value;
}

static void xboxusb_translate_xinput360(const u8 *p, struct ds2report *out)
{
    u16 buttons = 0;
    u8 lt = p[4];
    u8 rt = p[5];

    if (p[2] & 0x01)
        buttons |= DS2ButtonUp;
    if (p[2] & 0x02)
        buttons |= DS2ButtonDown;
    if (p[2] & 0x04)
        buttons |= DS2ButtonLeft;
    if (p[2] & 0x08)
        buttons |= DS2ButtonRight;
    if (p[2] & 0x10)
        buttons |= DS2ButtonStart;
    if (p[2] & 0x20)
        buttons |= DS2ButtonSelect;
    if (p[2] & 0x40)
        buttons |= DS2ButtonL3;
    if (p[2] & 0x80)
        buttons |= DS2ButtonR3;

    if (p[3] & 0x01)
        buttons |= DS2ButtonL1;
    if (p[3] & 0x02)
        buttons |= DS2ButtonR1;
    if (p[3] & 0x10)
        buttons |= DS2ButtonCross;
    if (p[3] & 0x20)
        buttons |= DS2ButtonCircle;
    if (p[3] & 0x40)
        buttons |= DS2ButtonSquare;
    if (p[3] & 0x80)
        buttons |= DS2ButtonTriangle;

    if (lt > 20)
        buttons |= DS2ButtonL2;
    if (rt > 20)
        buttons |= DS2ButtonR2;

    out->nButtonState = ~buttons;
    out->LeftStickX = xboxusb_axis_to_ds2(p[6], p[7]);
    out->LeftStickY = 255 - xboxusb_axis_to_ds2(p[8], p[9]);
    out->RightStickX = xboxusb_axis_to_ds2(p[10], p[11]);
    out->RightStickY = 255 - xboxusb_axis_to_ds2(p[12], p[13]);

    out->PressureUp = (buttons & DS2ButtonUp) ? 0xFF : 0x00;
    out->PressureDown = (buttons & DS2ButtonDown) ? 0xFF : 0x00;
    out->PressureLeft = (buttons & DS2ButtonLeft) ? 0xFF : 0x00;
    out->PressureRight = (buttons & DS2ButtonRight) ? 0xFF : 0x00;
    out->PressureTriangle = (buttons & DS2ButtonTriangle) ? 0xFF : 0x00;
    out->PressureCircle = (buttons & DS2ButtonCircle) ? 0xFF : 0x00;
    out->PressureCross = (buttons & DS2ButtonCross) ? 0xFF : 0x00;
    out->PressureSquare = (buttons & DS2ButtonSquare) ? 0xFF : 0x00;
    out->PressureL1 = (buttons & DS2ButtonL1) ? 0xFF : 0x00;
    out->PressureR1 = (buttons & DS2ButtonR1) ? 0xFF : 0x00;
    out->PressureL2 = lt;
    out->PressureR2 = rt;
}

static void xboxusb_translate_input(const u8 *in, int len, struct ds2report *out)
{
    u16 buttons = 0;
    u16 lt, rt;

    if (xboxpad.proto == XBOX_PROTO_360W && (in[0] & 0x08) == 0 && in[1] == 0x01 && len >= 18) {
        xboxusb_translate_xinput360(in + 4, out);
        return;
    }

    if (in[0] == 0x00 && in[1] == 0x14 && len >= 14) {
        xboxusb_translate_xinput360(in, out);
        return;
    }

    // Xbox One GIP input packet (in[0] == 0x20)
    lt = in[6] | (in[7] << 8);
    rt = in[8] | (in[9] << 8);

    if (in[5] & 0x01)
        buttons |= DS2ButtonUp;
    if (in[5] & 0x02)
        buttons |= DS2ButtonDown;
    if (in[5] & 0x04)
        buttons |= DS2ButtonLeft;
    if (in[5] & 0x08)
        buttons |= DS2ButtonRight;
    if (in[5] & 0x10)
        buttons |= DS2ButtonL1;
    if (in[5] & 0x20)
        buttons |= DS2ButtonR1;
    if (in[5] & 0x40)
        buttons |= DS2ButtonL3;
    if (in[5] & 0x80)
        buttons |= DS2ButtonR3;

    if (in[4] & 0x04)
        buttons |= DS2ButtonStart;
    if (in[4] & 0x08)
        buttons |= DS2ButtonSelect;
    if (in[4] & 0x10)
        buttons |= DS2ButtonCross;
    if (in[4] & 0x20)
        buttons |= DS2ButtonCircle;
    if (in[4] & 0x40)
        buttons |= DS2ButtonSquare;
    if (in[4] & 0x80)
        buttons |= DS2ButtonTriangle;

    if (lt > 0)
        buttons |= DS2ButtonL2;
    if (rt > 0)
        buttons |= DS2ButtonR2;

    out->nButtonState = ~buttons;
    out->LeftStickX = xboxusb_axis_to_ds2(in[10], in[11]);
    out->LeftStickY = 255 - xboxusb_axis_to_ds2(in[12], in[13]);
    out->RightStickX = xboxusb_axis_to_ds2(in[14], in[15]);
    out->RightStickY = 255 - xboxusb_axis_to_ds2(in[16], in[17]);

    out->PressureUp = (buttons & DS2ButtonUp) ? 0xFF : 0x00;
    out->PressureDown = (buttons & DS2ButtonDown) ? 0xFF : 0x00;
    out->PressureLeft = (buttons & DS2ButtonLeft) ? 0xFF : 0x00;
    out->PressureRight = (buttons & DS2ButtonRight) ? 0xFF : 0x00;
    out->PressureTriangle = (buttons & DS2ButtonTriangle) ? 0xFF : 0x00;
    out->PressureCircle = (buttons & DS2ButtonCircle) ? 0xFF : 0x00;
    out->PressureCross = (buttons & DS2ButtonCross) ? 0xFF : 0x00;
    out->PressureSquare = (buttons & DS2ButtonSquare) ? 0xFF : 0x00;
    out->PressureL1 = (buttons & DS2ButtonL1) ? 0xFF : 0x00;
    out->PressureR1 = (buttons & DS2ButtonR1) ? 0xFF : 0x00;
    out->PressureL2 = lt > 0x3FF ? 0xFF : (lt >> 2);
    out->PressureR2 = rt > 0x3FF ? 0xFF : (rt >> 2);
}

static void xboxusb_get_raw(char *dst, int size)
{
    u8 *out = (u8 *)dst;
    int i;

    if (size < RPC_REPORT_SIZE)
        return;

    xboxusb_memset(dst, 0, size);

    WaitSema(xboxpad.sema);

    out[0] = xboxpad.vid & 0xFF;
    out[1] = (xboxpad.vid >> 8) & 0xFF;
    out[2] = xboxpad.pid & 0xFF;
    out[3] = (xboxpad.pid >> 8) & 0xFF;
    out[4] = xboxpad.status;
    out[5] = xboxpad.reportLen;
    out[6] = xboxpad.epIn;
    out[7] = xboxpad.packetSize;

    for (i = 0; i < RAW_REPORT_SIZE; i++)
        out[8 + i] = xboxpad.report[i];

    SignalSema(xboxpad.sema);
}

static void xboxusb_get_data(char *dst, int size)
{
    if (size < 18)
        return;

    WaitSema(xboxpad.sema);
    xboxusb_memcpy(dst, &xboxpad.ds2, 18);
    SignalSema(xboxpad.sema);
}

static void *rpc_server(int cmd, void *data, int size)
{
    switch (cmd) {
        case XBOXUSB_GET_RAW:
            xboxusb_get_raw((char *)data, RPC_REPORT_SIZE);
            break;
        case XBOXUSB_GET_DATA:
            xboxusb_get_data((char *)data, 18);
            break;
        default:
            break;
    }

    return data;
}

static void rpc_thread(void *arg)
{
    SifRpcDataQueue_t qd;
    SifRpcServerData_t sd;

    sceSifInitRpc(0);
    sceSifSetRpcQueue(&qd, GetThreadId());
    sceSifRegisterRpc(&sd, XBOXUSB_BIND_RPC_ID, rpc_server, rpc_buf, NULL, NULL, &qd);
    sceSifRpcLoop(&qd);
}

int _start(int argc, char *argv[])
{
    iop_thread_t thread;
    iop_sema_t sema;
    int tid;

    xboxusb_memset(&xboxpad, 0, sizeof(xboxpad));
    xboxpad.devId = -1;
    xboxpad.controlEndp = -1;
    xboxpad.interruptEndp = -1;
    xboxpad.interruptOutEndp = -1;
    xboxusb_reset_ds2();

    sema.attr = 1;
    sema.initial = 1;
    sema.max = 1;
    sema.option = 0;
    xboxpad.sema = CreateSema(&sema);

    sema.initial = 0;
    xboxpad.transferSema = CreateSema(&sema);
    xboxpad.cmdSema = CreateSema(&sema);

    UsbRegisterDriver(&usb_driver);

    thread.attr = TH_C;
    thread.thread = rpc_thread;
    thread.priority = 40;
    thread.stacksize = 0x800;
    thread.option = 0;
    tid = CreateThread(&thread);
    if (tid > 0)
        StartThread(tid, NULL);

    thread.thread = xboxusb_poll_thread;
    thread.priority = 48;
    thread.stacksize = 0x800;
    tid = CreateThread(&thread);
    if (tid > 0)
        StartThread(tid, NULL);

    return MODULE_RESIDENT_END;
}
