// SPDX-License-Identifier: GPL-3.0-only
#include "rx_tap.h"

#ifdef __arm__
#include "rv_libc.h"
#else
#include <string.h>
#endif

void iap2_link_summary_clear_session(struct iap2_link_summary *summary)
{
    if (summary == NULL) {
        return;
    }

    summary->last_session = 0;
    summary->last_payload_len = 0;
}

void iap2_rx_tap_sync_summary(const struct iap2_link *link,
                              struct iap2_link_summary *summary)
{
    if (link == NULL || summary == NULL) {
        return;
    }

    summary->link_state = link->state;
    summary->pending_tx_mask = link->pending;
    summary->queued_slots = (uint32_t)link->count;
    summary->link_rx_accepted = link->rx_accepted;
    summary->my_seq = link->my_seq;
    summary->peer_seq = link->peer_seq;
    summary->last_ack = link->last_ack;
}

iap2_status_t iap2_rx_tap_init(struct iap2_rx_tap *tap)
{
    iap2_status_t st;

    if (tap == NULL) {
        return IAP2_STATUS_INVALID_ARG;
    }

    memset(tap, 0, sizeof(*tap));
    iap2_reassembler_init(&tap->reasm, tap->reasm_buf, sizeof(tap->reasm_buf));

    st = iap2_link_init(&tap->link, sizeof(tap->reasm_buf));
    if (st != IAP2_STATUS_OK) {
        return st;
    }

    iap2_link_summary_clear_session(&tap->summary);
    iap2_rx_tap_sync_summary(&tap->link, &tap->summary);
    return IAP2_STATUS_OK;
}

void iap2_rx_tap_reset(struct iap2_rx_tap *tap)
{
    if (tap == NULL) {
        return;
    }

    iap2_reassembler_reset(&tap->reasm);
    iap2_link_reset(&tap->link);
    iap2_link_summary_clear_session(&tap->summary);
    iap2_rx_tap_sync_summary(&tap->link, &tap->summary);
    if (tap->on_reset != NULL) {
        tap->on_reset(tap->callback_context);
    }
}

void iap2_rx_tap_disconnect(struct iap2_rx_tap *tap)
{
    if (tap == NULL) {
        return;
    }

    iap2_reassembler_reset(&tap->reasm);
    iap2_link_disconnect(&tap->link);
    iap2_link_summary_clear_session(&tap->summary);
    iap2_rx_tap_sync_summary(&tap->link, &tap->summary);
    if (tap->on_reset != NULL) {
        tap->on_reset(tap->callback_context);
    }
}

void iap2_rx_tap_snapshot(const struct iap2_rx_tap *tap,
                          struct iap2_rx_stats *out_stats,
                          struct iap2_link_summary *out_summary)
{
    if (tap == NULL) {
        return;
    }

    if (out_stats != NULL) {
        memcpy(out_stats, &tap->stats, sizeof(*out_stats));
    }
    if (out_summary != NULL) {
        memcpy(out_summary, &tap->summary, sizeof(*out_summary));
    }
}

bool iap2_hid_lookup_report_len(const struct iap2_hid_report_row *table,
                                size_t max_rows,
                                size_t max_report_len,
                                uint16_t report_id,
                                size_t *out_expected_len)
{
    size_t row_limit;
    size_t i;

    if (table == NULL || out_expected_len == NULL || max_rows == 0 ||
        max_report_len < 2U || report_id == 0U || report_id > 255U) {
        return false;
    }

    row_limit = (max_rows > IAP2_HID_MAX_REPORT_ROWS)
                    ? IAP2_HID_MAX_REPORT_ROWS
                    : max_rows;

    for (i = 0; i < row_limit; i++) {
        const struct iap2_hid_report_row *row = &table[i];

        if (row->body_size == 0U) {
            break;
        }
        if (row->report_id == 0U || row->report_id > 255U) {
            continue;
        }
        if (row->report_id == report_id) {
            if ((size_t)row->body_size > max_report_len - 1U) {
                return false;
            }
            *out_expected_len = 1U + (size_t)row->body_size;
            return true;
        }
    }

    return false;
}

static void record_malformed(struct iap2_rx_tap *tap,
                             uint8_t stage,
                             iap2_status_t st,
                             const uint8_t *data,
                             size_t len)
{
    tap->stats.last_mal_stage = stage;
    tap->stats.last_mal_status = (uint8_t)st;
    tap->stats.last_mal_len = (len > 0xFFFFU) ? 0xFFFFU : (uint16_t)len;
    for (size_t i = 0; i < IAP2_MAL_SAMPLE_MAX; i++) {
        tap->stats.last_mal_bytes[i] = (data != NULL && i < len) ? data[i] : 0U;
    }
}

static void record_link_pkt_hist(struct iap2_rx_tap *tap,
                                 const uint8_t *data,
                                 size_t len)
{
    if (data == NULL || len < IAP2_HEADER_LEN) {
        return;
    }
    if ((data[4] & IAP2_CTL_SYN) != 0U && len > IAP2_HEADER_LEN + 1U) {
        size_t plen = len - IAP2_HEADER_LEN - 1U;
        tap->stats.last_syn_len = (plen > 0xFFFFU) ? 0xFFFFU : (uint16_t)plen;
        for (size_t i = 0; i < IAP2_MAL_SAMPLE_MAX; i++) {
            tap->stats.last_syn_bytes[i] =
                (i < plen) ? data[IAP2_HEADER_LEN + i] : 0U;
        }
    }
    if (tap->stats.last_pkt_hist_len < IAP2_PKT_HIST_MAX) {
        uint8_t idx = tap->stats.last_pkt_hist_len++;
        tap->stats.last_pkt_ctl[idx] = data[4];
        tap->stats.last_pkt_sess[idx] = data[7];
    } else {
        for (size_t i = 0; i + 1U < IAP2_PKT_HIST_MAX; i++) {
            tap->stats.last_pkt_ctl[i] = tap->stats.last_pkt_ctl[i + 1U];
            tap->stats.last_pkt_sess[i] = tap->stats.last_pkt_sess[i + 1U];
        }
        tap->stats.last_pkt_ctl[IAP2_PKT_HIST_MAX - 1U] = data[4];
        tap->stats.last_pkt_sess[IAP2_PKT_HIST_MAX - 1U] = data[7];
    }
}

static bool is_valid_iap2_report_frame(const struct iap2_rx_tap *tap,
                                       const uint8_t *report,
                                       size_t report_len)
{
    uint8_t lc = report[1];
    bool valid_probe =
        iap2_detect_probe(report, report_len, report[0], report_len) ==
        IAP2_STATUS_OK;
    bool valid_sop =
        report_len >= 4U &&
        (lc & IAP2_LINK_CONTROL_RESERVED_MASK) == 0 &&
        (lc & IAP2_LINK_CONTROL_CONTINUE) == 0 &&
        report[2] == IAP2_SOP1 && report[3] == IAP2_SOP2;
    bool valid_cont =
        tap->reasm.in_progress &&
        (lc & IAP2_LINK_CONTROL_RESERVED_MASK) == 0 &&
        (lc & IAP2_LINK_CONTROL_CONTINUE) != 0;
    return valid_probe || valid_sop || valid_cont;
}

static iap2_tap_action_t handle_assembled_packet(
    struct iap2_rx_tap *tap,
    const struct iap2_assembled_packet *pkt)
{
    if (pkt->type == IAP2_PACKET_TYPE_PROBE) {
        iap2_status_t st = iap2_link_handle_probe(&tap->link);
        if (st != IAP2_STATUS_OK) {
            record_malformed(tap, IAP2_MAL_STAGE_LINK, st, pkt->data, pkt->len);
            tap->stats.rx_malformed++;
            iap2_rx_tap_sync_summary(&tap->link, &tap->summary);
            return IAP2_TAP_DROP_ERROR;
        }

        tap->stats.rx_iap2_probes++;
        if (tap->link.pending != 0U) {
            tap->stats.tx_queued_events++;
        }
        iap2_rx_tap_sync_summary(&tap->link, &tap->summary);
        return IAP2_TAP_CLAIMED_ACK;
    }

    if (pkt->type == IAP2_PACKET_TYPE_LINK) {
        struct iap2_link_rx_result rx_res;
        iap2_status_t st;

        tap->stats.rx_iap2_packets++;
        record_link_pkt_hist(tap, pkt->data, pkt->len);
        memset(&rx_res, 0, sizeof(rx_res));

        st = iap2_link_receive_packet(&tap->link, pkt->data, pkt->len, &rx_res);
        if ((uint8_t)tap->link.state > tap->stats.peak_link_state) {
            tap->stats.peak_link_state = (uint8_t)tap->link.state;
        }
        if (st == IAP2_STATUS_MALFORMED_CHECKSUM) {
            tap->stats.rx_bad_checksum++;
            iap2_rx_tap_sync_summary(&tap->link, &tap->summary);
            return IAP2_TAP_DROP_ERROR;
        }
        if (st != IAP2_STATUS_OK) {
            record_malformed(tap, IAP2_MAL_STAGE_LINK, st, pkt->data, pkt->len);
            tap->stats.rx_malformed++;
            iap2_rx_tap_sync_summary(&tap->link, &tap->summary);
            return IAP2_TAP_DROP_ERROR;
        }

        if (rx_res.packet_handled) {
            tap->stats.rx_link_handled++;
        }
        if (rx_res.has_payload) {
            tap->stats.rx_link_payloads++;
            tap->summary.last_session = rx_res.session;
            tap->summary.last_payload_len = (uint16_t)rx_res.payload_len;
            if (tap->on_payload != NULL) {
                tap->on_payload(tap->callback_context, rx_res.session,
                                rx_res.payload, rx_res.payload_len,
                                tap->now_ms);
            }
        } else if (tap->link.state == IAP2_LINK_STATE_DOWN) {
            iap2_link_summary_clear_session(&tap->summary);
            if (tap->on_reset != NULL) {
                tap->on_reset(tap->callback_context);
            }
        }
        if (tap->link.pending != 0U) {
            tap->stats.tx_queued_events++;
        }

        iap2_rx_tap_sync_summary(&tap->link, &tap->summary);
        return IAP2_TAP_CLAIMED_ACK;
    }

    record_malformed(tap, IAP2_MAL_STAGE_LINK, IAP2_STATUS_MALFORMED,
                     pkt->data, pkt->len);
    tap->stats.rx_malformed++;
    iap2_rx_tap_sync_summary(&tap->link, &tap->summary);
    return IAP2_TAP_DROP_ERROR;
}

iap2_tap_action_t iap2_rx_tap_process_report(
    struct iap2_rx_tap *tap,
    const struct iap2_hid_report_row *out_table,
    size_t max_rows,
    size_t max_report_len,
    const uint8_t *report,
    size_t report_len)
{
    size_t expected_report_len = 0;
    struct iap2_assembled_packet pkt;
    iap2_status_t st;

    if (tap == NULL) {
        return IAP2_TAP_DROP_ERROR;
    }

    tap->stats.rx_total_reports++;

    if (report == NULL || report_len < 2U || max_report_len < 2U ||
        report_len > max_report_len) {
        tap->stats.rx_bad_report++;
        return IAP2_TAP_PASSTHROUGH;
    }

    if (iap2_hid_lookup_report_len(out_table, max_rows, max_report_len,
                                   (uint16_t)report[0], &expected_report_len)) {
        /* Some head units (e.g. Panasonic DCU on Toyota Tacoma) send a full
         * iAP2 frame on a smaller report ID such as 0x11 (31 bytes vs 26).
         * Accept oversized reports within max_report_len when iAP2 framing matches. */
        if (report_len > expected_report_len &&
            !is_valid_iap2_report_frame(tap, report, report_len)) {
            tap->stats.rx_bad_report++;
            return IAP2_TAP_PASSTHROUGH;
        }
    } else {
        if (report[0] == 0U || !is_valid_iap2_report_frame(tap, report, report_len)) {
            tap->stats.rx_bad_report++;
            return IAP2_TAP_PASSTHROUGH;
        }
    }

    /*
     * Apple HID transports fragmented iAP1 reports with link_control in 0..3.
     * When no iAP2 assembly is in progress, a valid CONTINUE report belongs
     * to iAP1 and must pass through rather than being rejected as malformed.
     */
    if (!tap->reasm.in_progress && report_len >= 2U &&
        (report[1] & IAP2_LINK_CONTROL_CONTINUE) != 0 &&
        (report[1] & IAP2_LINK_CONTROL_RESERVED_MASK) == 0) {
        tap->stats.rx_iap1_passthrough++;
        return IAP2_TAP_PASSTHROUGH;
    }

    memset(&pkt, 0, sizeof(pkt));
    st = iap2_reassembler_process_report(&tap->reasm,
                                         report,
                                         report_len,
                                         report[0],
                                         report_len,
                                         &pkt);

    switch (st) {
    case IAP2_STATUS_UNCLAIMED:
        tap->stats.rx_iap1_passthrough++;
        return IAP2_TAP_PASSTHROUGH;

    case IAP2_STATUS_IN_PROGRESS:
        return IAP2_TAP_CLAIMED_ACK;

    case IAP2_STATUS_OK:
        return handle_assembled_packet(tap, &pkt);

    case IAP2_STATUS_MALFORMED_CHECKSUM:
        iap2_reassembler_reset(&tap->reasm);
        tap->stats.rx_bad_checksum++;
        return IAP2_TAP_DROP_ERROR;

    case IAP2_STATUS_MALFORMED:
    case IAP2_STATUS_BUFFER_TOO_SMALL:
    case IAP2_STATUS_INVALID_ARG:
    default:
        record_malformed(tap, IAP2_MAL_STAGE_REASM, st, report, report_len);
        iap2_reassembler_reset(&tap->reasm);
        tap->stats.rx_malformed++;
        return IAP2_TAP_DROP_ERROR;
    }
}
