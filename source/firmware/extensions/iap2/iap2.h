/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef IAP2_H
#define IAP2_H

#include <stddef.h>
#include <stdint.h>
#include "rx_tap.h"
#include "session.h"

#define IAP2_TEXT_CAPACITY 64

enum iap2_protocol_mode {
    IAP2_MODE_IAP1 = 0,
    IAP2_MODE_IAP2 = 1,
};

enum iap2_usb_identity {
    IAP2_USB_ID_IPOD = 0,     /* Stock 0x1261 + bcdUSB 2.10/BOS + 2 configs */
    IAP2_USB_ID_IPHONE = 1,   /* 0x12a8 + "iPhone" + bcdUSB 2.10/BOS + 2 configs */
    IAP2_USB_ID_CAR_ONLY = 2, /* 0x12a8 + "iPhone" + bcdUSB 2.10/BOS + 1 config (Audio+HID) */
};

#define IAP2_BAD_REASON_NONE          0U
#define IAP2_BAD_REASON_LEN_CAP       1U
#define IAP2_BAD_REASON_WVAL_MISMATCH 2U
#define IAP2_BAD_REASON_RX_TAP_BAD    3U

struct iap2_diag_state {
    uint8_t protocol_mode;      /* enum iap2_protocol_mode */
    uint8_t usb_identity;       /* enum iap2_usb_identity */
    uint8_t diag_logging;       /* 0 = Off, 1 = write /Revision/Data/Extensions/iap2/diag.txt */
    uint8_t usb_connected;      /* 1 = USBHID Activate currently connected */
    uint8_t tap_desired;        /* 0 = iAP1 passthrough, 1 = arm iAP2 on HID activate */
    uint8_t tap_active;         /* 1 = active session currently tapping HID SET_REPORT */
    uint8_t tx_desired;         /* 0 = RX-only, 1 = native EP3 IN TX enabled */
    uint8_t tx_active;          /* 1 = native EP3 IN TX leased for active session */
    uint8_t session_active;     /* 1 = USBHID session currently bound */
    uint8_t hold_acquired;      /* 1 = extension_hold currently held */
    uint8_t audio_route_usb;    /* AudioOutputRouteState[1] */
    uint8_t audio_route_applied;/* 1 = Topic-10 USB connect sent */
    uint8_t usb_audio_streaming;/* USBAudioState[streaming] */
    uint8_t usb_pcm_ready;      /* 1 = USBAudio_PcmCallback != NULL */
    uint32_t session_gen;       /* Incremented on session transitions */
    uint32_t hold_acquired_count;
    uint32_t hold_refused_count;
    uint32_t usb_host_rate;
    uint32_t digital_active_rate;
    uint32_t vendor_0x53_count;
    uint32_t vendor_0x51_count;
    uint32_t vendor_0x40_count;
    uint32_t usb_set_addr_count;
    uint32_t usb_set_cfg_count;
    uint32_t usb_set_iface_count;
    uint32_t hid_act_count;
    uint32_t usb_desc_dev_count;
    uint32_t usb_desc_cfg_count;
    uint32_t usb_desc_bos_count;
    uint32_t usb_desc_str_count;
    uint32_t tx_ep_sub_count;
    uint32_t tx_ep_ok_count;
    uint32_t tx_ep_err_count;
    uint32_t tx_open_fail_count;
    uint8_t usb_cfg_hist[8];
    uint8_t usb_cfg_hist_len;
    uint8_t last_vendor_req;
    uint16_t last_vendor_val;
    uint16_t last_vendor_len;
    uint8_t last_vendor_nodata_req;
    uint16_t last_vendor_nodata_val;
    uint16_t last_vendor_0x40_val;
    uint16_t last_vendor_0x40_idx;
    uint16_t bad_wvalue;
    uint16_t bad_len;
    uint16_t bad_expected;
    uint8_t bad_hs;
    uint8_t bad_reason;
    uint8_t bad_bytes[8];
    uint8_t last_sess_phase;
    uint32_t last_sess_rx_msgs;
    uint32_t last_sess_tx_msgs;
    uint16_t last_sess_rx_id;
    uint16_t last_sess_tx_id;
    uint16_t last_sess_head_ids[IAP2_RX_LOG_HEAD];
    uint8_t last_sess_head_count;
    uint16_t last_sess_tail_ids[IAP2_RX_LOG_TAIL];
    uint8_t last_sess_tail_count;
    struct iap2_rx_stats shared_rx_stats;
    struct iap2_link_summary shared_link_summary;
    struct iap2_session_summary shared_session_summary;
};

/* Coherent snapshot copied under IRQ mask for safe UI formatting outside lock */
struct iap2_diag_snapshot {
    uint8_t protocol_mode;
    uint8_t usb_identity;
    uint8_t diag_logging;
    uint8_t usb_connected;
    uint8_t tap_desired;
    uint8_t tap_active;
    uint8_t tx_desired;
    uint8_t tx_active;
    uint8_t session_active;
    uint8_t hold_acquired;
    uint8_t audio_route_usb;
    uint8_t audio_route_applied;
    uint8_t usb_audio_streaming;
    uint8_t usb_pcm_ready;
    uint32_t session_gen;
    uint32_t hold_acquired_count;
    uint32_t hold_refused_count;
    uint32_t usb_host_rate;
    uint32_t digital_active_rate;
    uint32_t vendor_0x53_count;
    uint32_t vendor_0x51_count;
    uint32_t vendor_0x40_count;
    uint32_t usb_set_addr_count;
    uint32_t usb_set_cfg_count;
    uint32_t usb_set_iface_count;
    uint32_t hid_act_count;
    uint32_t usb_desc_dev_count;
    uint32_t usb_desc_cfg_count;
    uint32_t usb_desc_bos_count;
    uint32_t usb_desc_str_count;
    uint32_t tx_ep_sub_count;
    uint32_t tx_ep_ok_count;
    uint32_t tx_ep_err_count;
    uint32_t tx_open_fail_count;
    uint8_t usb_cfg_hist[8];
    uint8_t usb_cfg_hist_len;
    uint8_t last_vendor_req;
    uint16_t last_vendor_val;
    uint16_t last_vendor_len;
    uint8_t last_vendor_nodata_req;
    uint16_t last_vendor_nodata_val;
    uint16_t last_vendor_0x40_val;
    uint16_t last_vendor_0x40_idx;
    uint16_t bad_wvalue;
    uint16_t bad_len;
    uint16_t bad_expected;
    uint8_t bad_hs;
    uint8_t bad_reason;
    uint8_t bad_bytes[8];
    uint8_t last_sess_phase;
    uint32_t last_sess_rx_msgs;
    uint32_t last_sess_tx_msgs;
    uint16_t last_sess_rx_id;
    uint16_t last_sess_tx_id;
    uint16_t last_sess_head_ids[IAP2_RX_LOG_HEAD];
    uint8_t last_sess_head_count;
    uint16_t last_sess_tail_ids[IAP2_RX_LOG_TAIL];
    uint8_t last_sess_tail_count;
    struct iap2_rx_stats rx_stats;
    struct iap2_link_summary link_summary;
    struct iap2_session_summary session_summary;
};

/* Core state lifecycle and snapshot */
void iap2_diag_init(struct iap2_diag_state *state);
void iap2_diag_record_session(struct iap2_diag_state *state,
                              const struct iap2_session_summary *ss);
void iap2_diag_snapshot(const struct iap2_diag_state *state, struct iap2_diag_snapshot *out);

/* Consumer Settings UI text formatting from coherent snapshot (outside IRQ lock) */
const char *iap2_ui_settings_caption(const struct iap2_diag_snapshot *snap);
const char *iap2_ui_protocol_caption(const struct iap2_diag_snapshot *snap);
const char *iap2_ui_identity_caption(const struct iap2_diag_snapshot *snap);
const char *iap2_ui_status_row(const struct iap2_diag_snapshot *snap);
const char *iap2_ui_status_caption(const struct iap2_diag_snapshot *snap);
const char *iap2_ui_diag_caption(const struct iap2_diag_snapshot *snap);
const char *iap2_ui_diag_line(const struct iap2_diag_snapshot *snap, size_t row_index);
size_t iap2_format_diag_report(const struct iap2_diag_snapshot *snap, char *buf, size_t cap);

#endif /* IAP2_H */
