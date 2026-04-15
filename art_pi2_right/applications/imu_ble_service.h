/*
 * imu_ble_service.h — BLE GATT service for IMU sensor data
 *
 * Custom service UUID: A7IM0001-B4E7-4C5F-9D2A-F163E80ACB00
 *
 * Characteristics:
 *   A7IM0002 (Read + Notify): 145-byte full IMU payload (all 11 channels)
 *   A7IM0003 (Read + Write) : 1-byte channel select (reserved, legacy)
 */

#ifndef IMU_BLE_SERVICE_H
#define IMU_BLE_SERVICE_H

#include <rtthread.h>
#include "host/ble_hs.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief  Full IMU notification payload — matches data_start serial format.
 *
 * Layout (all multi-byte fields are little-endian):
 *   [0..3]    timestamp_ms  uint32   milliseconds since boot
 *   [4]       hand_type     uint8    0x01=right, 0x00=left
 *   [5..124]  sensor[10][6] int16    ch0–ch9: ax,ay,az,gx,gy,gz  (120 bytes)
 *   [125..142] dorsal[9]    int16    ch10:    ax,ay,az,gx,gy,gz,mx,my,mz (18 bytes)
 *   [143..144] valid_mask   uint16   bit N=1 if channel N has valid data
 *
 * Total: 4+1+120+18+2 = 145 bytes.
 * Requires ATT_MTU >= 148 (145 payload + 3 ATT header).
 * syscfg.h sets BLE_ATT_PREFERRED_MTU=247, so a single notification suffices.
 */
typedef struct __attribute__((packed)) {
    uint32_t timestamp_ms;     /* ms since boot                          */
    uint8_t  hand_type;        /* 0x01 = right hand                      */
    int16_t  sensor[10][6];    /* ch0-ch9: [ax,ay,az,gx,gy,gz]          */
    int16_t  dorsal[9];        /* ch10:    [ax,ay,az,gx,gy,gz,mx,my,mz] */
    uint16_t valid_mask;       /* bit N = channel N valid (bits 0–10)    */
} imu_full_payload_t;          /* 145 bytes total                        */

/**
 * @brief  Register the IMU GATT service with NimBLE.
 *         Must be called after ble_svc_gatt_init() and before
 *         nimble_port_run() fires the sync callback.
 */
rt_err_t imu_ble_service_init(void);

/**
 * @brief  Return the GATT attribute value handle for the notify characteristic.
 *         Valid only after imu_ble_service_init() has been called.
 *         Used by imu_notify_thread to send notifications.
 */
uint16_t imu_ble_notify_handle(void);

/**
 * @brief  Update the active BLE connection handle.
 *         Pass a valid handle on connect, -1 on disconnect.
 */
void imu_ble_service_set_conn_handle(int32_t conn_handle);

/**
 * @brief  Return the currently selected IMU channel (0–10).
 *         Updated when the phone writes to the channel-select characteristic.
 */
int imu_ble_service_get_channel(void);

#ifdef __cplusplus
}
#endif

#endif /* IMU_BLE_SERVICE_H */
