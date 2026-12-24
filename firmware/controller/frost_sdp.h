#ifndef FROST_SDP_H
#define FROST_SDP_H
/*
 * SDP server of the pedal's own Bluetooth stack: it tells the phone that the pedal is an
 * A2DP Audio Sink. Written from the public Bluetooth Core Specification v5.4, Vol 3 Part B
 * (SDP), the A2DP specification v1.4 (5.3, service record for the Sink) and Bluetooth
 * Assigned Numbers (UUIDs, attribute 0x0311), which A2DP names as its source for those
 * values.
 *
 * Records
 *  - 0x00000000, the SDP server itself (Part B 5.2): ServiceRecordHandle, ServiceClassIDList
 *    (ServiceDiscoveryServer 0x1000) and VersionNumberList (1.0).
 *  - 0x00010000, Audio Sink (A2DP Table 5.2): ServiceClassIDList (Audio Sink 0x110B),
 *    ProtocolDescriptorList ((L2CAP, PSM 0x0019), (AVDTP, 0x0103)), BrowseGroupList
 *    (PublicBrowseRoot), BluetoothProfileDescriptorList (A2DP 0x110D, 0x0103), ServiceName
 *    (0x0100, "Frost Audio" by default) and SupportedFeatures (0x0311, Speaker by default).
 *  - Not included: LanguageBaseAttributeIDList (its language and encoding numbers come from
 *    ISO 639 and IANA, outside the allowed sources) and AVRCP Target (needs AVCTP).
 *
 * Requests: ServiceSearch, ServiceAttribute and ServiceSearchAttribute with 16-, 32- and
 * 128-bit UUIDs (Part B 2.5), attribute IDs and ranges, and continuation. The continuation
 * state is 4 octets (offset and a check of the request), so the server keeps nothing between
 * requests and refuses a continuation that does not belong to the request. Errors use the
 * codes of Part B 4.4.1.
 *
 * Rules: no heap, no floating point, no recursion (data elements are walked flat). Called
 * from frost_l2cap_poll() in the main loop. Multi-byte SDP fields are big-endian (4.1).
 */
#include <stdint.h>
#include "frost_l2cap.h"

#define FROST_SDP_RSP_MAX 128u            /* one response PDU, header included */
#define FROST_SDP_NAME_MAX 32u
#define FROST_SDP_SINK_HANDLE 0x00010000u

/* Error codes (Part B 4.4.1) */
enum {
    FROST_SDP_ERR_VERSION = 1, FROST_SDP_ERR_HANDLE = 2, FROST_SDP_ERR_SYNTAX = 3, FROST_SDP_ERR_PDU_SIZE = 4,
    FROST_SDP_ERR_CONTINUATION = 5, FROST_SDP_ERR_RESOURCES = 6
};

typedef struct {
    const char *name;                 /* ServiceName, UTF-8; NULL = "Frost Audio" */
    uint16_t features;                /* A2DP Sink SupportedFeatures; 0 = 0x0002 (Speaker) */
} frost_sdp_config;

typedef struct {
    uint16_t id;
    uint8_t len;
    const uint8_t *value;             /* one encoded data element */
} frost_sdp_attr;

typedef struct {
    frost_l2cap *l2;
    uint8_t name_el[2 + FROST_SDP_NAME_MAX];
    uint8_t features_el[3];
    frost_sdp_attr sink[7];
    uint8_t rsp[FROST_SDP_RSP_MAX];
    uint16_t requests, errors;
} frost_sdp;

/* Registers PSM 0x0001 on l2. Returns 0 when L2CAP has no room for the service. */
int frost_sdp_init(frost_sdp *s, frost_l2cap *l2, const frost_sdp_config *cfg);
#endif
