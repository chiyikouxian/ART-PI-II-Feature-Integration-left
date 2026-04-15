/*
 * imu_ble_service.c — BLE GATT service for IMU sensor data
 *
 * Service UUID:    A7IM0001-B4E7-4C5F-9D2A-F163E80ACB00
 * Notify chr UUID: A7IM0002-B4E7-4C5F-9D2A-F163E80ACB00  (Read + Notify)
 * Channel chr UUID:A7IM0003-B4E7-4C5F-9D2A-F163E80ACB00  (Read + Write)
 *
 * UUID byte layout (BLE_UUID128_INIT = LSB first):
 *   Byte index in UUID128:  [0 ]  [1 ]  [2 ]  [3 ]  [4 ]  [5 ]  [6 ]  [7 ]
 *   Canonical UUID segment: node[5..0]                                 clock_seq_hi
 *   A7IM0001 canonical:     00   CB    0A    E8    63    F1    2A    9D
 *                           5F   4C    E7    B4    01    00    4D    A7
 * The two "variable" bytes are at position [12..13] (service/chr discriminator)
 * and [14..15] (A7=0xA7, IM=0x4D where 'I'=0x49 but we use 0x4D for 'M').
 */

#include <rtthread.h>
#include <string.h>
#include "imu_ble_service.h"
#include "host/ble_gatt.h"
#include "host/ble_uuid.h"
#include "os/os_mbuf.h"

/* Include mpu6050 thread API for live sensor reads */
#include "../mpu6050/mpu6050_thread.h"

#define DBG_SECTION_NAME  "IMU_SVC"
#define DBG_LEVEL          DBG_INFO
#include <rtdbg.h>

/* ── 128-bit UUIDs (LSB first) ────────────────────────────────────────────── */

static const ble_uuid128_t _svc_uuid =
    BLE_UUID128_INIT(0x00, 0xCB, 0x0A, 0xE8, 0x63, 0xF1, 0x2A, 0x9D,
                     0x5F, 0x4C, 0xE7, 0xB4, 0x01, 0x00, 0x4D, 0xA7);

static const ble_uuid128_t _notify_chr_uuid =
    BLE_UUID128_INIT(0x00, 0xCB, 0x0A, 0xE8, 0x63, 0xF1, 0x2A, 0x9D,
                     0x5F, 0x4C, 0xE7, 0xB4, 0x02, 0x00, 0x4D, 0xA7);

static const ble_uuid128_t _channel_chr_uuid =
    BLE_UUID128_INIT(0x00, 0xCB, 0x0A, 0xE8, 0x63, 0xF1, 0x2A, 0x9D,
                     0x5F, 0x4C, 0xE7, 0xB4, 0x03, 0x00, 0x4D, 0xA7);

/* ── State ────────────────────────────────────────────────────────────────── */
static uint16_t        _notify_handle = 0;
static volatile int    _channel       = 0;     /* selected IMU channel */

/* ── Characteristic access callbacks ─────────────────────────────────────── */

/*
 * IMU notify characteristic — READ returns the latest sample from _channel.
 * NOTIFY is handled externally by imu_notify_thread.c.
 */
static int _notify_chr_access(uint16_t conn_handle, uint16_t attr_handle,
                               struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)attr_handle;
    (void)arg;

    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR)
        return BLE_ATT_ERR_UNLIKELY;

    imu_full_payload_t pld;
    rt_memset(&pld, 0, sizeof(pld));
    pld.timestamp_ms = (uint32_t)(rt_tick_get() * 1000u / RT_TICK_PER_SECOND);
    pld.hand_type    = 0x01u;  /* right hand */

    for (int i = 0; i < 10; i++) {
        mpu_channel_data_t d;
        if (mpu_get_channel_data(i, &d) == RT_EOK && d.valid) {
            pld.sensor[i][0] = d.ax;
            pld.sensor[i][1] = d.ay;
            pld.sensor[i][2] = d.az;
            pld.sensor[i][3] = d.gx;
            pld.sensor[i][4] = d.gy;
            pld.sensor[i][5] = d.gz;
            pld.valid_mask  |= (uint16_t)(1u << i);
        }
    }
    /* ch10: dorsal ICM-20948 */
    {
        mpu_channel_data_t d;
        if (mpu_get_channel_data(10, &d) == RT_EOK && d.valid) {
            pld.dorsal[0] = d.ax; pld.dorsal[1] = d.ay; pld.dorsal[2] = d.az;
            pld.dorsal[3] = d.gx; pld.dorsal[4] = d.gy; pld.dorsal[5] = d.gz;
            pld.dorsal[6] = d.mx; pld.dorsal[7] = d.my; pld.dorsal[8] = d.mz;
            pld.valid_mask |= (uint16_t)(1u << 10);
        }
    }

    return os_mbuf_append(ctxt->om, &pld, sizeof(pld));
}

/*
 * Channel-select characteristic — READ returns current channel; WRITE updates it.
 */
static int _channel_chr_access(uint16_t conn_handle, uint16_t attr_handle,
                                struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)attr_handle;
    (void)arg;

    if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        if (OS_MBUF_PKTLEN(ctxt->om) != 1)
            return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        uint8_t ch = 0;
        os_mbuf_copydata(ctxt->om, 0, 1, &ch);
        if (ch > 10)
            return 0x13; /* BLE_ATT_ERR_VALUE_NOT_ALLOWED */
        _channel = (int)ch;
        LOG_I("channel set to %d", _channel);
        return 0;
    }

    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        uint8_t ch = (uint8_t)_channel;
        return os_mbuf_append(ctxt->om, &ch, 1);
    }

    return BLE_ATT_ERR_UNLIKELY;
}

/* ── GATT service table ───────────────────────────────────────────────────── */

static const struct ble_gatt_svc_def _gatt_svcs[] = {
    {
        .type     = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid     = &_svc_uuid.u,
        .includes = NULL,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                /* IMU data: readable and notifiable */
                .uuid        = &_notify_chr_uuid.u,
                .access_cb   = _notify_chr_access,
                .arg         = NULL,
                .descriptors = NULL,
                .flags       = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
                .val_handle  = &_notify_handle,
            },
            {
                /* Channel select: readable and writable */
                .uuid        = &_channel_chr_uuid.u,
                .access_cb   = _channel_chr_access,
                .arg         = NULL,
                .descriptors = NULL,
                .flags       = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE,
                .val_handle  = NULL,
            },
            { 0 }  /* sentinel */
        },
    },
    { 0 }  /* sentinel */
};

/* ── Public API ───────────────────────────────────────────────────────────── */

rt_err_t imu_ble_service_init(void)
{
    int rc;

    rc = ble_gatts_count_cfg(_gatt_svcs);
    if (rc != 0) {
        LOG_E("ble_gatts_count_cfg failed: %d", rc);
        return -RT_ERROR;
    }

    rc = ble_gatts_add_svcs(_gatt_svcs);
    if (rc != 0) {
        LOG_E("ble_gatts_add_svcs failed: %d", rc);
        return -RT_ERROR;
    }

    LOG_I("IMU GATT service registered (handle allocated after sync)");
    return RT_EOK;
}

uint16_t imu_ble_notify_handle(void)
{
    return _notify_handle;
}

int imu_ble_service_get_channel(void)
{
    return _channel;
}

/* conn_handle is not used in this file but stored for future use */
void imu_ble_service_set_conn_handle(int32_t conn_handle)
{
    (void)conn_handle;   /* imu_notify_thread owns the connection handle */
}
