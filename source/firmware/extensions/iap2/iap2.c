/* SPDX-License-Identifier: GPL-3.0-only */
#include "iap2.h"

#ifdef __arm__
#include "rv_libc.h"
#define format_text(buf, size, ...) rv_format(buf, size, __VA_ARGS__)
#else
#include <stdio.h>
#define format_text(buf, size, ...) ((uint32_t)snprintf(buf, size, __VA_ARGS__))
#endif

static void clear_rx_stats(struct iap2_rx_stats *stats)
{
    stats->rx_total_reports = 0;
    stats->rx_iap1_passthrough = 0;
    stats->rx_bad_report = 0;
    stats->rx_iap2_probes = 0;
    stats->rx_iap2_packets = 0;
    stats->rx_link_handled = 0;
    stats->rx_link_payloads = 0;
    stats->rx_bad_checksum = 0;
    stats->rx_malformed = 0;
    stats->tx_queued_events = 0;
    stats->last_mal_stage = IAP2_MAL_STAGE_NONE;
    stats->last_mal_status = 0;
    stats->last_mal_len = 0;
    for (size_t i = 0; i < IAP2_MAL_SAMPLE_MAX; i++)
        stats->last_mal_bytes[i] = 0;
    stats->peak_link_state = 0;
    stats->last_pkt_hist_len = 0;
    for (size_t i = 0; i < IAP2_PKT_HIST_MAX; i++) {
        stats->last_pkt_ctl[i] = 0;
        stats->last_pkt_sess[i] = 0;
    }
}

static void clear_link_summary(struct iap2_link_summary *summary)
{
    summary->link_state = (iap2_link_state_t)0;
    summary->pending_tx_mask = 0;
    summary->queued_slots = 0;
    summary->link_rx_accepted = 0;
    summary->my_seq = 0;
    summary->peer_seq = 0;
    summary->last_ack = 0;
    summary->last_session = 0;
    summary->last_payload_len = 0;
}

static void clear_session_summary(struct iap2_session_summary *summary)
{
    summary->phase = IAP2_SESSION_PHASE_IDLE;
    summary->authenticated = false;
    summary->identified = false;
    summary->audio_active = false;
    summary->now_playing_active = false;
    summary->hid_active = false;
    summary->audio_rate = 0;
    summary->rx_messages = 0;
    summary->tx_messages = 0;
    summary->last_rx_msg_id = 0;
    summary->last_tx_msg_id = 0;
    summary->car_current_ma = 0;
    summary->hid_control_count = 0;
    summary->artwork_transfers = 0;
    summary->last_artwork_bytes = 0;
    summary->artwork_phase = 0;
    summary->media_mask = 0;
    summary->playback_mask = 0;
    summary->library_mask = 0;
    summary->lib_tracks_sent = 0;
    summary->lib_tracks_total = 0;
    summary->lib_playlists_sent = 0;
    summary->lib_playlists_total = 0;
    summary->lib_phase = 0;
    summary->play_cmd_count = 0;
    summary->play_cmd_suppressed = 0;
    summary->last_play_cmd_id = 0;
    summary->car_name[0] = '\0';
    summary->car_model[0] = '\0';
    summary->car_manufacturer[0] = '\0';
    for (size_t i = 0; i < IAP2_RX_LOG_HEAD; i++)
        summary->rx_head_ids[i] = 0;
    summary->rx_head_count = 0;
    for (size_t i = 0; i < IAP2_RX_LOG_TAIL; i++)
        summary->rx_tail_ids[i] = 0;
    summary->rx_tail_count = 0;
}

void iap2_diag_init(struct iap2_diag_state *state)
{
    if (!state)
        return;
    state->protocol_mode = IAP2_MODE_IAP2;
    state->usb_identity = IAP2_USB_ID_IPOD;
    state->diag_logging = 0;
    state->usb_connected = 0;
    state->tap_desired = 0;
    state->tap_active = 0;
    state->tx_desired = 0;
    state->tx_active = 0;
    state->session_active = 0;
    state->hold_acquired = 0;
    state->audio_route_usb = 0;
    state->audio_route_applied = 0;
    state->usb_audio_streaming = 0;
    state->usb_pcm_ready = 0;
    state->session_gen = 0;
    state->hold_acquired_count = 0;
    state->hold_refused_count = 0;
    state->usb_host_rate = 0;
    state->digital_active_rate = 0;
    state->vendor_0x53_count = 0;
    state->vendor_0x51_count = 0;
    state->vendor_0x40_count = 0;
    state->usb_set_addr_count = 0;
    state->usb_set_cfg_count = 0;
    state->usb_set_iface_count = 0;
    state->hid_act_count = 0;
    state->usb_desc_dev_count = 0;
    state->usb_desc_cfg_count = 0;
    state->usb_desc_bos_count = 0;
    state->usb_desc_str_count = 0;
    state->tx_ep_sub_count = 0;
    state->tx_ep_ok_count = 0;
    state->tx_ep_err_count = 0;
    state->tx_open_fail_count = 0;
    for (size_t i = 0; i < sizeof(state->usb_cfg_hist); i++)
        state->usb_cfg_hist[i] = 0;
    state->usb_cfg_hist_len = 0;
    state->last_vendor_req = 0;
    state->last_vendor_val = 0;
    state->last_vendor_len = 0;
    state->last_vendor_nodata_req = 0;
    state->last_vendor_nodata_val = 0;
    state->last_vendor_0x40_val = 0;
    state->last_vendor_0x40_idx = 0;
    state->bad_wvalue = 0;
    state->bad_len = 0;
    state->bad_expected = 0;
    state->bad_hs = 0;
    state->bad_reason = IAP2_BAD_REASON_NONE;
    for (size_t i = 0; i < sizeof(state->bad_bytes); i++)
        state->bad_bytes[i] = 0;
    state->last_sess_phase = 0;
    state->last_sess_rx_msgs = 0;
    state->last_sess_tx_msgs = 0;
    state->last_sess_rx_id = 0;
    state->last_sess_tx_id = 0;
    state->last_sess_head_count = 0;
    for (size_t i = 0; i < IAP2_RX_LOG_HEAD; i++)
        state->last_sess_head_ids[i] = 0;
    state->last_sess_tail_count = 0;
    for (size_t i = 0; i < IAP2_RX_LOG_TAIL; i++)
        state->last_sess_tail_ids[i] = 0;
    clear_rx_stats(&state->shared_rx_stats);
    clear_link_summary(&state->shared_link_summary);
    clear_session_summary(&state->shared_session_summary);
}

void iap2_diag_record_session(struct iap2_diag_state *state,
                              const struct iap2_session_summary *ss)
{
    if (!state || !ss)
        return;
    if (ss->phase == IAP2_SESSION_PHASE_IDLE &&
        ss->rx_messages == 0U && ss->tx_messages == 0U &&
        ss->rx_head_count == 0U && ss->rx_tail_count == 0U)
        return;
    state->last_sess_phase = (uint8_t)ss->phase;
    state->last_sess_rx_msgs = ss->rx_messages;
    state->last_sess_tx_msgs = ss->tx_messages;
    state->last_sess_rx_id = ss->last_rx_msg_id;
    state->last_sess_tx_id = ss->last_tx_msg_id;
    state->last_sess_head_count = ss->rx_head_count;
    for (size_t i = 0; i < IAP2_RX_LOG_HEAD; i++)
        state->last_sess_head_ids[i] = ss->rx_head_ids[i];
    state->last_sess_tail_count = ss->rx_tail_count;
    for (size_t i = 0; i < IAP2_RX_LOG_TAIL; i++)
        state->last_sess_tail_ids[i] = ss->rx_tail_ids[i];
}

void iap2_diag_snapshot(const struct iap2_diag_state *state, struct iap2_diag_snapshot *out)
{
    if (!out)
        return;
    if (!state) {
        out->protocol_mode = IAP2_MODE_IAP2;
        out->usb_identity = IAP2_USB_ID_IPOD;
        out->diag_logging = 0;
        out->usb_connected = 0;
        out->tap_desired = 0;
        out->tap_active = 0;
        out->tx_desired = 0;
        out->tx_active = 0;
        out->session_active = 0;
        out->hold_acquired = 0;
        out->audio_route_usb = 0;
        out->audio_route_applied = 0;
        out->usb_audio_streaming = 0;
        out->usb_pcm_ready = 0;
        out->session_gen = 0;
        out->hold_acquired_count = 0;
        out->hold_refused_count = 0;
        out->usb_host_rate = 0;
        out->digital_active_rate = 0;
        out->vendor_0x53_count = 0;
        out->vendor_0x51_count = 0;
        out->vendor_0x40_count = 0;
        out->usb_set_addr_count = 0;
        out->usb_set_cfg_count = 0;
        out->usb_set_iface_count = 0;
        out->hid_act_count = 0;
        out->usb_desc_dev_count = 0;
        out->usb_desc_cfg_count = 0;
        out->usb_desc_bos_count = 0;
        out->usb_desc_str_count = 0;
        out->tx_ep_sub_count = 0;
        out->tx_ep_ok_count = 0;
        out->tx_ep_err_count = 0;
        out->tx_open_fail_count = 0;
        for (size_t i = 0; i < sizeof(out->usb_cfg_hist); i++)
            out->usb_cfg_hist[i] = 0;
        out->usb_cfg_hist_len = 0;
        out->last_vendor_req = 0;
        out->last_vendor_val = 0;
        out->last_vendor_len = 0;
        out->last_vendor_nodata_req = 0;
        out->last_vendor_nodata_val = 0;
        out->last_vendor_0x40_val = 0;
        out->last_vendor_0x40_idx = 0;
        out->bad_wvalue = 0;
        out->bad_len = 0;
        out->bad_expected = 0;
        out->bad_hs = 0;
        out->bad_reason = IAP2_BAD_REASON_NONE;
        for (size_t i = 0; i < sizeof(out->bad_bytes); i++)
            out->bad_bytes[i] = 0;
        out->last_sess_phase = 0;
        out->last_sess_rx_msgs = 0;
        out->last_sess_tx_msgs = 0;
        out->last_sess_rx_id = 0;
        out->last_sess_tx_id = 0;
        out->last_sess_head_count = 0;
        for (size_t i = 0; i < IAP2_RX_LOG_HEAD; i++)
            out->last_sess_head_ids[i] = 0;
        out->last_sess_tail_count = 0;
        for (size_t i = 0; i < IAP2_RX_LOG_TAIL; i++)
            out->last_sess_tail_ids[i] = 0;
        clear_rx_stats(&out->rx_stats);
        clear_link_summary(&out->link_summary);
        clear_session_summary(&out->session_summary);
        return;
    }
    out->protocol_mode = state->protocol_mode;
    out->usb_identity = state->usb_identity;
    out->diag_logging = state->diag_logging;
    out->usb_connected = state->usb_connected;
    out->tap_desired = state->tap_desired;
    out->tap_active = state->tap_active;
    out->tx_desired = state->tx_desired;
    out->tx_active = state->tx_active;
    out->session_active = state->session_active;
    out->hold_acquired = state->hold_acquired;
    out->audio_route_usb = state->audio_route_usb;
    out->audio_route_applied = state->audio_route_applied;
    out->usb_audio_streaming = state->usb_audio_streaming;
    out->usb_pcm_ready = state->usb_pcm_ready;
    out->session_gen = state->session_gen;
    out->hold_acquired_count = state->hold_acquired_count;
    out->hold_refused_count = state->hold_refused_count;
    out->usb_host_rate = state->usb_host_rate;
    out->digital_active_rate = state->digital_active_rate;
    out->vendor_0x53_count = state->vendor_0x53_count;
    out->vendor_0x51_count = state->vendor_0x51_count;
    out->vendor_0x40_count = state->vendor_0x40_count;
    out->usb_set_addr_count = state->usb_set_addr_count;
    out->usb_set_cfg_count = state->usb_set_cfg_count;
    out->usb_set_iface_count = state->usb_set_iface_count;
    out->hid_act_count = state->hid_act_count;
    out->usb_desc_dev_count = state->usb_desc_dev_count;
    out->usb_desc_cfg_count = state->usb_desc_cfg_count;
    out->usb_desc_bos_count = state->usb_desc_bos_count;
    out->usb_desc_str_count = state->usb_desc_str_count;
    out->tx_ep_sub_count = state->tx_ep_sub_count;
    out->tx_ep_ok_count = state->tx_ep_ok_count;
    out->tx_ep_err_count = state->tx_ep_err_count;
    out->tx_open_fail_count = state->tx_open_fail_count;
    out->usb_cfg_hist_len = state->usb_cfg_hist_len;
    for (size_t i = 0U; i < 8U; i++)
        out->usb_cfg_hist[i] = state->usb_cfg_hist[i];
    out->last_vendor_req = state->last_vendor_req;
    out->last_vendor_val = state->last_vendor_val;
    out->last_vendor_len = state->last_vendor_len;
    out->last_vendor_nodata_req = state->last_vendor_nodata_req;
    out->last_vendor_nodata_val = state->last_vendor_nodata_val;
    out->last_vendor_0x40_val = state->last_vendor_0x40_val;
    out->last_vendor_0x40_idx = state->last_vendor_0x40_idx;
    out->bad_wvalue = state->bad_wvalue;
    out->bad_len = state->bad_len;
    out->bad_expected = state->bad_expected;
    out->bad_hs = state->bad_hs;
    out->bad_reason = state->bad_reason;
    for (size_t i = 0; i < sizeof(out->bad_bytes); i++)
        out->bad_bytes[i] = state->bad_bytes[i];
    out->last_sess_phase = state->last_sess_phase;
    out->last_sess_rx_msgs = state->last_sess_rx_msgs;
    out->last_sess_tx_msgs = state->last_sess_tx_msgs;
    out->last_sess_rx_id = state->last_sess_rx_id;
    out->last_sess_tx_id = state->last_sess_tx_id;
    out->last_sess_head_count = state->last_sess_head_count;
    for (size_t i = 0; i < IAP2_RX_LOG_HEAD; i++)
        out->last_sess_head_ids[i] = state->last_sess_head_ids[i];
    out->last_sess_tail_count = state->last_sess_tail_count;
    for (size_t i = 0; i < IAP2_RX_LOG_TAIL; i++)
        out->last_sess_tail_ids[i] = state->last_sess_tail_ids[i];
    out->rx_stats = state->shared_rx_stats;
    out->link_summary = state->shared_link_summary;
    out->session_summary = state->shared_session_summary;
}

static int is_replug_pending(const struct iap2_diag_snapshot *snap)
{
    if (!snap || !snap->usb_connected)
        return 0;
    if (snap->tap_desired != snap->tap_active)
        return 1;
    if (snap->tap_desired && snap->tx_desired != snap->tx_active)
        return 1;
    return 0;
}

const char *iap2_ui_settings_caption(const struct iap2_diag_snapshot *snap)
{
    if (snap && snap->tx_active && snap->session_summary.phase == IAP2_SESSION_PHASE_READY)
        return "iAP2 Connected";
    if (!snap || snap->protocol_mode == IAP2_MODE_IAP2)
        return "iAP2 (Newer cars)";
    return "iAP1 (Older cars)";
}

const char *iap2_ui_protocol_caption(const struct iap2_diag_snapshot *snap)
{
    if (!snap || snap->protocol_mode == IAP2_MODE_IAP2)
        return "Newer cars (USB)";
    return "Older cars & docks";
}

const char *iap2_ui_identity_caption(const struct iap2_diag_snapshot *snap)
{
    if (!snap || snap->protocol_mode == IAP2_MODE_IAP1)
        return "iAP2 mode only";
    if (snap->usb_identity == IAP2_USB_ID_IPHONE)
        return "iPhone ID (Sync 4)";
    if (snap->usb_identity == IAP2_USB_ID_CAR_ONLY)
        return "Audio+HID only (no disk)";
    return "iPod (PC sync + cars)";
}

const char *iap2_ui_status_row(const struct iap2_diag_snapshot *snap)
{
    static char buf[IAP2_TEXT_CAPACITY];
    if (!snap)
        return "Ready (iAP2)";
    if (is_replug_pending(snap))
        return "Replug USB";
    if (snap->tx_active) {
        if (snap->session_summary.phase == IAP2_SESSION_PHASE_READY) {
            if (snap->session_summary.audio_active &&
                snap->session_summary.audio_rate >= 1000U) {
                format_text(buf, sizeof(buf), "Connected (%luk)",
                            (unsigned long)(snap->session_summary.audio_rate / 1000U));
                return buf;
            }
            return "Connected";
        }
        return "Connecting...";
    }
    if (snap->protocol_mode == IAP2_MODE_IAP1)
        return "Classic (iAP1)";
    return "Ready (iAP2)";
}

const char *iap2_ui_status_caption(const struct iap2_diag_snapshot *snap)
{
    if (!snap)
        return "Waiting for car";
    if (is_replug_pending(snap))
        return "Replug to switch";
    if (snap->tx_active) {
        if (snap->session_summary.phase == IAP2_SESSION_PHASE_READY) {
            if (snap->session_summary.audio_active)
                return "USB audio active";
            return "Car connected";
        }
        return "Connecting...";
    }
    if (snap->protocol_mode == IAP2_MODE_IAP1)
        return "Stock iAP1 active";
    return "Waiting for car";
}

const char *iap2_ui_diag_caption(const struct iap2_diag_snapshot *snap)
{
    if (snap && snap->diag_logging)
        return "Writes Data/.../diag.txt";
    return "Off (no disk writes)";
}

#define APPEND_DIAG(buf, pos, cap, ...) \
    do { \
        if ((pos) + 1U < (cap)) { \
            uint32_t _n = format_text((buf) + (pos), (uint32_t)((cap) - (pos)), __VA_ARGS__); \
            if ((pos) + _n >= (cap)) \
                (pos) = (cap) - 1U; \
            else \
                (pos) += _n; \
        } \
    } while (0)

const char *iap2_ui_diag_line(const struct iap2_diag_snapshot *snap, size_t row_index)
{
    static char line_buf[IAP2_TEXT_CAPACITY];
    if (!snap)
        return "-";

    switch (row_index) {
    case 0U: {
        const char *mfr = snap->session_summary.car_manufacturer;
        const char *mdl = snap->session_summary.car_model;
        const char *nm = snap->session_summary.car_name;
        if (mfr[0] && mdl[0])
            format_text(line_buf, sizeof(line_buf), "%s %s", mfr, mdl);
        else if (mdl[0])
            format_text(line_buf, sizeof(line_buf), "%s", mdl);
        else if (nm[0])
            format_text(line_buf, sizeof(line_buf), "%s", nm);
        else if (mfr[0])
            format_text(line_buf, sizeof(line_buf), "%s", mfr);
        else
            return snap->tx_active ? "Car connected" : "Waiting for car";
        return line_buf;
    }
    case 1U:
        format_text(line_buf, sizeof(line_buf), "P%u RX:%lu TX:%lu",
                    (unsigned)snap->session_summary.phase,
                    (unsigned long)snap->session_summary.rx_messages,
                    (unsigned long)snap->session_summary.tx_messages);
        return line_buf;
    case 2U:
        format_text(line_buf, sizeof(line_buf), "R:%u(%u) S:%u P:%u %luk",
                    (unsigned)snap->audio_route_usb,
                    (unsigned)snap->audio_route_applied,
                    (unsigned)snap->usb_audio_streaming,
                    (unsigned)snap->usb_pcm_ready,
                    (unsigned long)(snap->usb_host_rate / 1000U));
        return line_buf;
    case 3U:
        if (snap->session_summary.rx_head_count == 0U)
            return "No messages yet";
        format_text(line_buf, sizeof(line_buf), "Head:%04X Last:%04X",
                    (unsigned)snap->session_summary.rx_head_ids[0],
                    (unsigned)snap->session_summary.last_rx_msg_id);
        return line_buf;
    case 4U:
        format_text(line_buf, sizeof(line_buf), "Cmd:%u Blk:%u (%04X)",
                    (unsigned)snap->session_summary.play_cmd_count,
                    (unsigned)snap->session_summary.play_cmd_suppressed,
                    (unsigned)snap->session_summary.last_play_cmd_id);
        return line_buf;
    case 5U:
        return snap->diag_logging ? "Data/.../iap2/diag.txt" : "Logging is Off";
    default:
        return "-";
    }
}

size_t iap2_format_diag_report(const struct iap2_diag_snapshot *snap, char *buf, size_t cap)
{
    if (!buf || cap == 0U)
        return 0U;
    buf[0] = '\0';
    if (!snap)
        return 0U;

    const struct iap2_session_summary *ss = &snap->session_summary;
    const struct iap2_rx_stats *rx = &snap->rx_stats;
    const struct iap2_link_summary *lk = &snap->link_summary;
    size_t pos = 0U;

    APPEND_DIAG(buf, pos, cap, "RevisionOS Car Audio v1.3.3\r\n");
    APPEND_DIAG(buf, pos, cap, "Mode:%s Id:%u USB:%u Tap:%u TX:%u Phase:%u\r\n",
                (snap->protocol_mode == IAP2_MODE_IAP1) ? "iAP1" : "iAP2",
                (unsigned)snap->usb_identity,
                (unsigned)snap->usb_connected,
                (unsigned)snap->tap_active,
                (unsigned)snap->tx_active,
                (unsigned)ss->phase);
    APPEND_DIAG(buf, pos, cap, "Car Name:%s\r\nModel:%s\r\nMfr:%s\r\nCurrent:%umA\r\n",
                ss->car_name[0] ? ss->car_name : "-",
                ss->car_model[0] ? ss->car_model : "-",
                ss->car_manufacturer[0] ? ss->car_manufacturer : "-",
                (unsigned)ss->car_current_ma);
    APPEND_DIAG(buf, pos, cap, "Link State:%u RxAcc:%lu PendingTx:%02x Seq:%u/%u Ack:%u Sess:%u\r\n",
                (unsigned)lk->link_state,
                (unsigned long)lk->link_rx_accepted,
                (unsigned)lk->pending_tx_mask,
                (unsigned)lk->my_seq,
                (unsigned)lk->peer_seq,
                (unsigned)lk->last_ack,
                (unsigned)lk->last_session);
    APPEND_DIAG(buf, pos, cap, "RX Reports:%lu iAP1:%lu Bad:%lu Probe:%lu Pkt:%lu CsumErr:%lu Mal:%lu\r\n",
                (unsigned long)rx->rx_total_reports,
                (unsigned long)rx->rx_iap1_passthrough,
                (unsigned long)rx->rx_bad_report,
                (unsigned long)rx->rx_iap2_probes,
                (unsigned long)rx->rx_iap2_packets,
                (unsigned long)rx->rx_bad_checksum,
                (unsigned long)rx->rx_malformed);
    APPEND_DIAG(buf, pos, cap, "Audio Route:%u(app:%u) Act:%u Strm:%u PCM:%u Host:%lu Dig:%lu\r\n",
                (unsigned)snap->audio_route_usb,
                (unsigned)snap->audio_route_applied,
                (unsigned)(ss->audio_active ? 1U : 0U),
                (unsigned)snap->usb_audio_streaming,
                (unsigned)snap->usb_pcm_ready,
                (unsigned long)snap->usb_host_rate,
                (unsigned long)snap->digital_active_rate);
    APPEND_DIAG(buf, pos, cap, "Ctrl RX:%lu TX:%lu LastRX:%04x LastTX:%04x NP:%u HID:%u(%u)\r\n",
                (unsigned long)ss->rx_messages,
                (unsigned long)ss->tx_messages,
                (unsigned)ss->last_rx_msg_id,
                (unsigned)ss->last_tx_msg_id,
                (unsigned)(ss->now_playing_active ? 1U : 0U),
                (unsigned)(ss->hid_active ? 1U : 0U),
                (unsigned)ss->hid_control_count);
    APPEND_DIAG(buf, pos, cap, "Play Cmd:%u Suppressed:%u Last:%04x\r\n",
                (unsigned)ss->play_cmd_count,
                (unsigned)ss->play_cmd_suppressed,
                (unsigned)ss->last_play_cmd_id);
    APPEND_DIAG(buf, pos, cap, "Lib Phase:%u Tracks:%lu/%lu Pl:%u/%u\r\n",
                (unsigned)ss->lib_phase,
                (unsigned long)ss->lib_tracks_sent,
                (unsigned long)ss->lib_tracks_total,
                (unsigned)ss->lib_playlists_sent,
                (unsigned)ss->lib_playlists_total);
    APPEND_DIAG(buf, pos, cap, "Art Xfers:%lu LastBytes:%lu Phase:%u\r\n",
                (unsigned long)ss->artwork_transfers,
                (unsigned long)ss->last_artwork_bytes,
                (unsigned)ss->artwork_phase);

    APPEND_DIAG(buf, pos, cap, "RX Head:");
    for (size_t i = 0; i < ss->rx_head_count && i < IAP2_RX_LOG_HEAD; i++)
        APPEND_DIAG(buf, pos, cap, " %04x", (unsigned)ss->rx_head_ids[i]);
    APPEND_DIAG(buf, pos, cap, "\r\nRX Tail:");
    for (size_t i = 0; i < ss->rx_tail_count && i < IAP2_RX_LOG_TAIL; i++)
        APPEND_DIAG(buf, pos, cap, " %04x", (unsigned)ss->rx_tail_ids[i]);
    APPEND_DIAG(buf, pos, cap, "\r\n");

    APPEND_DIAG(buf, pos, cap,
                "Vendor: 53=%lu 51=%lu 40=%lu(%04x/%04x) In=%02x/%04x(%u) Nd=%02x/%04x\r\n",
                (unsigned long)snap->vendor_0x53_count,
                (unsigned long)snap->vendor_0x51_count,
                (unsigned long)snap->vendor_0x40_count,
                (unsigned)snap->last_vendor_0x40_val,
                (unsigned)snap->last_vendor_0x40_idx,
                (unsigned)snap->last_vendor_req,
                (unsigned)snap->last_vendor_val,
                (unsigned)snap->last_vendor_len,
                (unsigned)snap->last_vendor_nodata_req,
                (unsigned)snap->last_vendor_nodata_val);

    APPEND_DIAG(buf, pos, cap,
                "USB Setup: Addr=%lu Cfg=%lu[",
                (unsigned long)snap->usb_set_addr_count,
                (unsigned long)snap->usb_set_cfg_count);
    for (size_t i = 0U; i < snap->usb_cfg_hist_len && i < 8U; i++)
        APPEND_DIAG(buf, pos, cap, "%s%u", i ? "," : "", (unsigned)snap->usb_cfg_hist[i]);
    APPEND_DIAG(buf, pos, cap, "] If=%lu HidAct=%lu\r\n",
                (unsigned long)snap->usb_set_iface_count,
                (unsigned long)snap->hid_act_count);
    APPEND_DIAG(buf, pos, cap,
                "GetDesc: Dev=%lu Cfg=%lu Bos=%lu Str=%lu\r\n",
                (unsigned long)snap->usb_desc_dev_count,
                (unsigned long)snap->usb_desc_cfg_count,
                (unsigned long)snap->usb_desc_bos_count,
                (unsigned long)snap->usb_desc_str_count);
    APPEND_DIAG(buf, pos, cap,
                "TX Ep: Sub=%lu Ok=%lu Err=%lu OpenFail=%lu\r\n",
                (unsigned long)snap->tx_ep_sub_count,
                (unsigned long)snap->tx_ep_ok_count,
                (unsigned long)snap->tx_ep_err_count,
                (unsigned long)snap->tx_open_fail_count);

    if (snap->bad_reason != IAP2_BAD_REASON_NONE) {
        APPEND_DIAG(buf, pos, cap,
                    "LastBad: r=%u hs=%u wv=%04x len=%u/%u b=%02x%02x%02x%02x%02x%02x%02x%02x\r\n",
                    (unsigned)snap->bad_reason,
                    (unsigned)snap->bad_hs,
                    (unsigned)snap->bad_wvalue,
                    (unsigned)snap->bad_len,
                    (unsigned)snap->bad_expected,
                    (unsigned)snap->bad_bytes[0],
                    (unsigned)snap->bad_bytes[1],
                    (unsigned)snap->bad_bytes[2],
                    (unsigned)snap->bad_bytes[3],
                    (unsigned)snap->bad_bytes[4],
                    (unsigned)snap->bad_bytes[5],
                    (unsigned)snap->bad_bytes[6],
                    (unsigned)snap->bad_bytes[7]);
    }

    if (rx->last_mal_stage != IAP2_MAL_STAGE_NONE) {
        size_t n = rx->last_mal_len;
        if (n > IAP2_MAL_SAMPLE_MAX)
            n = IAP2_MAL_SAMPLE_MAX;
        APPEND_DIAG(buf, pos, cap, "LastMal: st=%u/%u len=%u b=",
                    (unsigned)rx->last_mal_stage,
                    (unsigned)rx->last_mal_status,
                    (unsigned)rx->last_mal_len);
        for (size_t i = 0; i < n; i++)
            APPEND_DIAG(buf, pos, cap, "%02x", (unsigned)rx->last_mal_bytes[i]);
        APPEND_DIAG(buf, pos, cap, "\r\n");
    }

    if (rx->peak_link_state > 0U || rx->last_pkt_hist_len > 0U) {
        APPEND_DIAG(buf, pos, cap, "LastLink: Peak=%u Pkt=[",
                    (unsigned)rx->peak_link_state);
        for (size_t i = 0; i < rx->last_pkt_hist_len && i < IAP2_PKT_HIST_MAX; i++) {
            APPEND_DIAG(buf, pos, cap, "%s%02x/%02x",
                        i ? "," : "",
                        (unsigned)rx->last_pkt_ctl[i],
                        (unsigned)rx->last_pkt_sess[i]);
        }
        APPEND_DIAG(buf, pos, cap, "]\r\n");
    }

    if (rx->last_syn_len > 0U) {
        size_t n = rx->last_syn_len;
        if (n > IAP2_MAL_SAMPLE_MAX)
            n = IAP2_MAL_SAMPLE_MAX;
        APPEND_DIAG(buf, pos, cap, "LastSyn: len=%u b=", (unsigned)rx->last_syn_len);
        for (size_t i = 0; i < n; i++)
            APPEND_DIAG(buf, pos, cap, "%02x", (unsigned)rx->last_syn_bytes[i]);
        APPEND_DIAG(buf, pos, cap, "\r\n");
    }

    if ((snap->last_sess_phase > 0U || snap->last_sess_rx_msgs > 0U ||
         snap->last_sess_tx_msgs > 0U) &&
        ss->phase == IAP2_SESSION_PHASE_IDLE &&
        ss->rx_messages == 0U && ss->tx_messages == 0U) {
        APPEND_DIAG(buf, pos, cap, "LastSess: P=%u RX=%lu TX=%lu Last=%04x/%04x H=",
                    (unsigned)snap->last_sess_phase,
                    (unsigned long)snap->last_sess_rx_msgs,
                    (unsigned long)snap->last_sess_tx_msgs,
                    (unsigned)snap->last_sess_rx_id,
                    (unsigned)snap->last_sess_tx_id);
        for (size_t i = 0; i < snap->last_sess_head_count && i < IAP2_RX_LOG_HEAD; i++)
            APPEND_DIAG(buf, pos, cap, "%s%04x", i ? "," : "", (unsigned)snap->last_sess_head_ids[i]);
        APPEND_DIAG(buf, pos, cap, " T=");
        for (size_t i = 0; i < snap->last_sess_tail_count && i < IAP2_RX_LOG_TAIL; i++)
            APPEND_DIAG(buf, pos, cap, "%s%04x", i ? "," : "", (unsigned)snap->last_sess_tail_ids[i]);
        APPEND_DIAG(buf, pos, cap, "\r\n");
    }

    return pos;
}
