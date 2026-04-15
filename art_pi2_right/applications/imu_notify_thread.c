/*
 * imu_notify_thread.c — periodic BLE notification sender for IMU data
 *
 * Reads all 11 IMU channels, packs a 145-byte imu_full_payload_t struct
 * (matching the data_start serial format), and sends a BLE notification
 * every NOTIFY_INTERVAL_MS milliseconds when a client is subscribed.
 *
 * Payload layout: timestamp(4) + hand_type(1) + sensor[10][6](120) +
 *                 dorsal[9](18) + valid_mask(2) = 145 bytes.
 * Requires ATT_MTU >= 148; syscfg.h requests 247.
 */

#include <rtthread.h>
#include "imu_notify_thread.h"
#include "imu_ble_service.h"

#include "host/ble_gatt.h"
#include "host/ble_hs_mbuf.h"

/* Include mpu6050 thread API */
#include "../mpu6050/mpu6050_thread.h"

#define DBG_SECTION_NAME  "IMU_NTFY"
#define DBG_LEVEL          DBG_INFO
#include <rtdbg.h>

/* ── Config ───────────────────────────────────────────────────────────────── */
#define NOTIFY_INTERVAL_MS        100    /* 10 Hz */
#define NOTIFY_THREAD_PRIO        22
#define NOTIFY_THREAD_STACK_SIZE  3072

/* ── State ────────────────────────────────────────────────────────────────── */
static struct rt_thread   _thread;
static rt_uint8_t         _stack[NOTIFY_THREAD_STACK_SIZE];
static volatile int32_t   _conn_handle = -1;
static volatile rt_bool_t _subscribed  = RT_FALSE;

/* ── Public: update connection handle ────────────────────────────────────── */
void imu_notify_set_conn_handle(int32_t conn_handle)
{
    _conn_handle = conn_handle;
    if (conn_handle < 0)
        _subscribed = RT_FALSE;   /* auto-clear on disconnect */
}

/* ── Public: update CCCD subscription state ──────────────────────────────── */
void imu_notify_set_subscribed(rt_bool_t subscribed)
{
    _subscribed = subscribed;
    LOG_I("notify subscription %s", subscribed ? "enabled" : "disabled");
}

/* ── Thread entry ─────────────────────────────────────────────────────────── */
static void _notify_entry(void *param)
{
    (void)param;
    LOG_I("IMU notify thread started (%d ms interval)", NOTIFY_INTERVAL_MS);

    while (1) {
        rt_thread_mdelay(NOTIFY_INTERVAL_MS);

        /* Skip if not connected or client has not subscribed to notifications */
        int32_t ch_local = _conn_handle;
        if (ch_local < 0 || !_subscribed)
            continue;

        /* Build 145-byte full payload (all 11 channels) */
        imu_full_payload_t pld;
        rt_memset(&pld, 0, sizeof(pld));
        pld.timestamp_ms = (uint32_t)(rt_tick_get() * 1000u / RT_TICK_PER_SECOND);
        pld.hand_type    = 0x01u;   /* right hand */

        /* ch0–ch9: MPU6050 sensors */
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

        /* ch10: dorsal ICM-20948 (with magnetometer) */
        {
            mpu_channel_data_t d;
            if (mpu_get_channel_data(10, &d) == RT_EOK && d.valid) {
                pld.dorsal[0] = d.ax; pld.dorsal[1] = d.ay; pld.dorsal[2] = d.az;
                pld.dorsal[3] = d.gx; pld.dorsal[4] = d.gy; pld.dorsal[5] = d.gz;
                pld.dorsal[6] = d.mx; pld.dorsal[7] = d.my; pld.dorsal[8] = d.mz;
                pld.valid_mask |= (uint16_t)(1u << 10);
            }
        }

        /* Allocate mbuf and send notification */
        struct os_mbuf *om = ble_hs_mbuf_from_flat(&pld, sizeof(pld));
        if (!om) {
            LOG_W("mbuf alloc failed — skip notify");
            continue;
        }

        int rc = ble_gattc_notify_custom(
            (uint16_t)ch_local,
            imu_ble_notify_handle(),
            om
        );

        if (rc == BLE_HS_ENOTCONN) {
            LOG_D("stale conn handle — clearing");
            _conn_handle = -1;
        } else if (rc != 0) {
            LOG_D("notify err %d", rc);
        }
    }
}

/* ── Start ────────────────────────────────────────────────────────────────── */
rt_err_t imu_notify_thread_start(void)
{
    rt_err_t ret = rt_thread_init(
        &_thread,
        "imu_ntfy",
        _notify_entry,
        RT_NULL,
        _stack,
        sizeof(_stack),
        NOTIFY_THREAD_PRIO,
        10
    );
    if (ret != RT_EOK) {
        LOG_E("thread init failed: %d", ret);
        return ret;
    }
    return rt_thread_startup(&_thread);
}
