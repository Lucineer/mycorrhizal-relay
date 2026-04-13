/**
 * mycorrhizal-relay.h — Mycorrhizal network relay for agent communication
 *
 * Inspired by fungal mycelium networks: agents form relay chains
 * that route messages through intermediate nodes, creating emergent
 * communication pathways that no single agent designed.
 *
 * Properties:
 *   - Relay chains form dynamically based on proximity and trust
 *   - Messages gain "nutrient context" (metadata) at each hop
 *   - Overused relays degrade (energy cost), promoting alternative paths
 *   - Spore packets broadcast discovery probes to find new routes
 *   - The network topology emerges from local decisions, not global design
 *
 * Zero malloc in hot path. Static allocation. C99. No deps beyond -lm.
 *
 * Part of the fleet-stdlib vessel-stdlib monorepo.
 */

#ifndef MYCORRHIZAL_RELAY_H
#define MYCORRHIZAL_RELAY_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

/* ═══ Network Constants ═══ */
#define MYCO_MAX_AGENTS      64     /* max agents in network */
#define MYCO_MAX_CHANNELS    16     /* communication channels */
#define MYCO_MAX_HOPS        8      /* max relay hops per message */
#define MYCO_MAX_RELAY_TABLE 128    /* relay routing table entries */
#define MYCO_MAX_OUTBOX      16     /* pending messages per agent */
#define MYCO_MAX_SPORES      8      /* active discovery probes */
#define MYCO_PACKET_SIZE     256    /* max message payload bytes */
#define MYCO_TRUST_DECAY     0.995f /* trust decay per tick */
#define MYCO_ENERGY_PER_HOP  0.1f   /* energy cost per relay hop */
#define MYCO_DISCOVERY_INTERVAL 100 /* ticks between spore broadcasts */

/* ═══ Packet ═══ */
typedef struct {
    uint8_t  src;            /* source agent ID */
    uint8_t  dst;            /* destination agent ID (0xFF = broadcast) */
    uint8_t  channel;        /* channel ID */
    uint8_t  hop_count;      /* hops taken so far */
    uint8_t  ttl;            /* time-to-live (max hops) */
    uint8_t  type;           /* packet type */
    uint8_t  payload[MYCO_PACKET_SIZE];
    uint16_t payload_len;
    float    nutrient;       /* accumulated context value from relay hops */
    float    energy_cost;    /* total energy consumed */
} MycoPacket;

/* Packet types */
#define MYCO_MSG_DATA       0x01  /* application data */
#define MYCO_MSG_SPORE      0x02  /* discovery probe */
#define MYCO_MSG_ACK        0x03  /* relay acknowledgment */
#define MYCO_MSG_TRUST      0x04  /* trust update */
#define MYCO_MSG_ROUTE      0x05  /* route advertisement */
#define MYCO_MSG_PRUNE      0x06  /* relay degradation notice */

/* ═══ Relay Table Entry ═══ */
typedef struct {
    uint8_t  src;            /* message source */
    uint8_t  next_hop;       /* next agent to relay through */
    uint8_t  dst;            /* final destination */
    uint8_t  channel;
    float    trust;          /* [0,1] reliability score */
    float    latency;        /* average hops */
    uint32_t use_count;      /* times this route was used */
    uint32_t fail_count;     /* times this route failed */
    uint32_t last_used;      /* tick of last use */
    bool     active;         /* route is valid */
} MycoRelayEntry;

/* ═══ Agent Node ═══ */
typedef struct {
    uint8_t  id;
    float    energy;         /* current energy level */
    float    energy_max;
    float    trust_table[MYCO_MAX_AGENTS]; /* trust in each agent */
    float    bandwidth;      /* messages/tick this agent can relay */
    float    bandwidth_used; /* current tick usage */
    uint32_t messages_sent;
    uint32_t messages_relayed;
    uint32_t messages_received;
    bool     alive;
    bool     is_relay;       /* can this agent relay for others? */
} MycoAgent;

/* ═══ Spore (Discovery Probe) ═══ */
typedef struct {
    uint8_t  origin;         /* originating agent */
    uint8_t  ttl;            /* remaining hops */
    uint8_t  path[MYCO_MAX_HOPS]; /* agents visited */
    uint8_t  path_len;
    uint32_t birth_tick;
    bool     active;
} MycoSpore;

/* ═══ Network State ═══ */
typedef struct {
    MycoAgent       agents[MYCO_MAX_AGENTS];
    MycoRelayEntry  relay_table[MYCO_MAX_RELAY_TABLE];
    MycoSpore       spores[MYCO_MAX_SPORES];
    uint8_t         agent_count;
    uint32_t        tick;
    
    /* Per-agent outboxes */
    struct {
        MycoPacket packets[MYCO_MAX_OUTBOX];
        uint8_t    count;
    } outbox[MYCO_MAX_AGENTS];
    
    /* Per-agent inboxes */
    struct {
        MycoPacket packets[MYCO_MAX_OUTBOX];
        uint8_t    count;
    } inbox[MYCO_MAX_AGENTS];
    
    /* Statistics */
    uint32_t total_packets_sent;
    uint32_t total_packets_relayed;
    uint32_t total_packets_delivered;
    uint32_t total_packets_dropped;
    uint32_t total_spores_sent;
    uint32_t routes_discovered;
} MycoNetwork;

/* ═══ API ═══ */

/** Initialize network */
void myco_init(MycoNetwork *net);

/** Register an agent */
int myco_add_agent(MycoNetwork *net, uint8_t id, float energy,
                   bool is_relay);

/** Send a packet through the mycorrhizal network */
int myco_send(MycoNetwork *net, uint8_t src, uint8_t dst,
              uint8_t channel, const uint8_t *payload, uint16_t len,
              uint8_t ttl);

/** Broadcast to all agents on a channel */
int myco_broadcast(MycoNetwork *net, uint8_t src, uint8_t channel,
                   const uint8_t *payload, uint16_t len);

/** Process one network tick — relay, deliver, discover */
int myco_tick(MycoNetwork *net);

/** Deliver inbox messages to an agent (call per agent per tick) */
int myco_deliver(MycoNetwork *net, uint8_t agent_id,
                 MycoPacket *out, uint8_t max);

/** Get trust score between two agents */
float myco_trust(MycoNetwork *net, uint8_t a, uint8_t b);

/** Update trust after interaction */
void myco_trust_update(MycoNetwork *net, uint8_t a, uint8_t b,
                       float delta);

/** Get best relay route from src to dst */
const MycoRelayEntry *myco_best_route(MycoNetwork *net,
                                       uint8_t src, uint8_t dst);

/** Network statistics */
void myco_stats(MycoNetwork *net, uint32_t *sent, uint32_t *relayed,
                uint32_t *delivered, uint32_t *dropped, uint32_t *routes);

/** Run all unit tests */
int myco_test(void);

#endif
