/**
 * mycorrhizal-relay.c — Mycorrhizal network relay implementation
 *
 * The relay works like fungal mycelium:
 *   1. Agents connect to nearby trusted neighbors
 *   2. Messages hop through relay chains
 *   3. Each hop adds "nutrient" context and costs energy
 *   4. Spore probes discover new routes
 *   5. Overused relays degrade, promoting path diversity
 *   6. Trust decays over time — relationships need maintenance
 *
 * The network topology is emergent — no central routing table.
 * Each agent only knows its local neighborhood. Routes form
 * from accumulated local decisions.
 *
 * Build: gcc -std=c99 -O2 -o test_mycorrhizal test_mycorrhizal.c mycorrhizal-relay.c
 */

#include "mycorrhizal-relay.h"
#include <string.h>
#include <stdio.h>

/* ═══ Init ═══ */

void myco_init(MycoNetwork *net) {
    if (!net) return;
    memset(net, 0, sizeof(*net));
}

int myco_add_agent(MycoNetwork *net, uint8_t id, float energy,
                   bool is_relay) {
    if (!net || id >= MYCO_MAX_AGENTS) return -1;
    if (net->agents[id].alive) return -1; /* already registered */

    MycoAgent *a = &net->agents[id];
    a->id = id;
    a->energy = energy;
    a->energy_max = energy;
    a->bandwidth = 10.0f; /* default 10 msgs/tick */
    a->is_relay = is_relay;
    a->alive = true;

    /* Initialize trust — self-trust is 1.0 */
    for (int i = 0; i < MYCO_MAX_AGENTS; i++) {
        a->trust_table[i] = (i == id) ? 1.0f : 0.5f; /* neutral start */
    }

    if (id >= net->agent_count) net->agent_count = id + 1;
    return 0;
}

/* ═══ Trust ═══ */

float myco_trust(MycoNetwork *net, uint8_t a, uint8_t b) {
    if (!net || a >= MYCO_MAX_AGENTS || b >= MYCO_MAX_AGENTS) return 0.0f;
    return net->agents[a].trust_table[b];
}

void myco_trust_update(MycoNetwork *net, uint8_t a, uint8_t b,
                       float delta) {
    if (!net || a >= MYCO_MAX_AGENTS || b >= MYCO_MAX_AGENTS) return;

    float *trust = &net->agents[a].trust_table[b];
    *trust += delta;
    if (*trust < 0.0f) *trust = 0.0f;
    if (*trust > 1.0f) *trust = 1.0f;
}

/* ═══ Routing ═══ */

static MycoRelayEntry *find_route(MycoNetwork *net,
                                   uint8_t src, uint8_t dst,
                                   uint8_t channel) {
    for (int i = 0; i < MYCO_MAX_RELAY_TABLE; i++) {
        MycoRelayEntry *e = &net->relay_table[i];
        if (e->active && e->src == src && e->dst == dst &&
            (channel == 0xFF || e->channel == channel)) {
            return e;
        }
    }
    return NULL;
}

static MycoRelayEntry *alloc_route(MycoNetwork *net) {
    /* Find inactive slot, then oldest */
    MycoRelayEntry *oldest = NULL;
    uint32_t oldest_tick = UINT32_MAX;

    for (int i = 0; i < MYCO_MAX_RELAY_TABLE; i++) {
        if (!net->relay_table[i].active) return &net->relay_table[i];
        if (net->relay_table[i].last_used < oldest_tick) {
            oldest_tick = net->relay_table[i].last_used;
            oldest = &net->relay_table[i];
        }
    }
    return oldest; /* evict LRU */
}

static void learn_route(MycoNetwork *net, uint8_t src, uint8_t next,
                        uint8_t dst, uint8_t channel, float trust) {
    MycoRelayEntry *existing = find_route(net, src, dst, channel);
    if (existing) {
        /* Update existing — blend trust */
        existing->next_hop = next;
        existing->trust = existing->trust * 0.7f + trust * 0.3f;
        existing->last_used = net->tick;
        return;
    }

    MycoRelayEntry *e = alloc_route(net);
    if (e) {
        e->src = src;
        e->next_hop = next;
        e->dst = dst;
        e->channel = channel;
        e->trust = trust;
        e->latency = 1.0f;
        e->use_count = 0;
        e->fail_count = 0;
        e->last_used = net->tick;
        e->active = true;
        net->routes_discovered++;
    }
}

const MycoRelayEntry *myco_best_route(MycoNetwork *net,
                                       uint8_t src, uint8_t dst) {
    const MycoRelayEntry *best = NULL;
    float best_score = -1.0f;

    for (int i = 0; i < MYCO_MAX_RELAY_TABLE; i++) {
        const MycoRelayEntry *e = &net->relay_table[i];
        if (!e->active || e->src != src || e->dst != dst) continue;

        /* Score = trust * (1 - latency/max) * (use_count decay) */
        float use_factor = 1.0f;
        if (e->use_count > 100) use_factor = 100.0f / e->use_count;

        float score = e->trust * use_factor;
        if (score > best_score) {
            best_score = score;
            best = e;
        }
    }
    return best;
}

/* ═══ Spore Discovery ═══ */

static void broadcast_spore(MycoNetwork *net, uint8_t origin) {
    MycoSpore *spore = NULL;
    for (int i = 0; i < MYCO_MAX_SPORES; i++) {
        if (!net->spores[i].active) { spore = &net->spores[i]; break; }
    }
    if (!spore) return; /* no spore slots */

    spore->origin = origin;
    spore->ttl = MYCO_MAX_HOPS;
    spore->path[0] = origin;
    spore->path_len = 1;
    spore->birth_tick = net->tick;
    spore->active = true;
    net->total_spores_sent++;
}

static void process_spores(MycoNetwork *net) {
    for (int i = 0; i < MYCO_MAX_SPORES; i++) {
        MycoSpore *s = &net->spores[i];
        if (!s->active) continue;

        if (s->ttl == 0) {
            s->active = false;
            continue;
        }

        /* Spore visits each trusted neighbor */
        uint8_t last = s->path[s->path_len - 1];
        MycoAgent *src_agent = &net->agents[last];
        if (!src_agent->alive) { s->active = false; continue; }

        int expanded = 0;
        for (uint8_t n = 0; n < MYCO_MAX_AGENTS; n++) {
            if (!net->agents[n].alive) continue;
            if (n == last) continue;

            /* Check if already in path (no cycles) */
            bool in_path = false;
            for (uint8_t p = 0; p < s->path_len; p++) {
                if (s->path[p] == n) { in_path = true; break; }
            }
            if (in_path) continue;

            /* Only relay through agents we trust */
            float trust = src_agent->trust_table[n];
            if (trust < 0.3f) continue;

            /* Learn route: origin -> n -> origin (reverse path) */
            learn_route(net, s->origin, n, last, 0xFF, trust);
            learn_route(net, n, s->origin, last, 0xFF,
                        net->agents[n].trust_table[s->origin]);

            if (!expanded && s->path_len < MYCO_MAX_HOPS) {
                s->path[s->path_len++] = n;
                expanded = 1;
            }
        }

        if (!expanded) s->active = false;
        s->ttl--;
    }
}

/* ═══ Send / Relay / Deliver ═══ */

int myco_send(MycoNetwork *net, uint8_t src, uint8_t dst,
              uint8_t channel, const uint8_t *payload, uint16_t len,
              uint8_t ttl) {
    if (!net || src >= MYCO_MAX_AGENTS || dst >= MYCO_MAX_AGENTS ||
        !net->agents[src].alive || !net->agents[dst].alive) return -1;
    if (len > MYCO_PACKET_SIZE) return -1;

    MycoPacket pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.src = src;
    pkt.dst = dst;
    pkt.channel = channel;
    pkt.ttl = ttl > 0 ? ttl : MYCO_MAX_HOPS;
    pkt.type = MYCO_MSG_DATA;
    pkt.hop_count = 0;
    pkt.nutrient = 0.0f;
    pkt.energy_cost = 0.0f;
    pkt.payload_len = len;
    if (len > 0 && payload) memcpy(pkt.payload, payload, len);

    /* Add to outbox */
    if (net->outbox[src].count >= MYCO_MAX_OUTBOX) return -1;
    net->outbox[src].packets[net->outbox[src].count++] = pkt;
    net->agents[src].messages_sent++;
    net->total_packets_sent++;
    return 0;
}

int myco_broadcast(MycoNetwork *net, uint8_t src, uint8_t channel,
                   const uint8_t *payload, uint16_t len) {
    if (!net || src >= MYCO_MAX_AGENTS) return -1;
    int count = 0;
    for (uint8_t i = 0; i < MYCO_MAX_AGENTS; i++) {
        if (i == src || !net->agents[i].alive) continue;
        if (myco_send(net, src, i, channel, payload, len, MYCO_MAX_HOPS) == 0)
            count++;
    }
    return count;
}

static int relay_packet(MycoNetwork *net, MycoPacket *pkt) {
    if (!pkt || pkt->hop_count >= pkt->ttl) {
        net->total_packets_dropped++;
        return -1;
    }

    uint8_t current = (pkt->hop_count == 0) ? pkt->src : pkt->dst;
    /* For relay, find next hop from current position */

    /* Direct delivery? */
    if (net->agents[pkt->dst].alive &&
        myco_trust(net, current, pkt->dst) >= 0.3f) {
        /* Can reach directly — deliver */
        pkt->hop_count++;
        pkt->energy_cost += MYCO_ENERGY_PER_HOP;
        pkt->nutrient += 0.01f * myco_trust(net, current, pkt->dst);

        if (net->inbox[pkt->dst].count < MYCO_MAX_OUTBOX) {
            net->inbox[pkt->dst].packets[net->inbox[pkt->dst].count++] = *pkt;
            net->total_packets_delivered++;
            return 0;
        }
    }

    /* Need relay — find intermediate */
    const MycoRelayEntry *route = myco_best_route(net, current, pkt->dst);
    if (route && net->agents[route->next_hop].alive &&
        net->agents[route->next_hop].is_relay &&
        myco_trust(net, current, route->next_hop) >= 0.3f) {

        pkt->hop_count++;
        pkt->energy_cost += MYCO_ENERGY_PER_HOP;
        pkt->nutrient += 0.01f * route->trust;

        /* Update route stats */
        MycoRelayEntry *mutable_route = (MycoRelayEntry *)route;
        mutable_route->use_count++;
        mutable_route->last_used = net->tick;

        /* Energy cost to relay agent */
        net->agents[route->next_hop].energy -= MYCO_ENERGY_PER_HOP;
        net->agents[route->next_hop].messages_relayed++;
        net->agents[route->next_hop].bandwidth_used += 1.0f;
        net->total_packets_relayed++;

        /* Trust: successful relay strengthens relationship */
        myco_trust_update(net, current, route->next_hop, 0.01f);
        myco_trust_update(net, route->next_hop, current, 0.005f);

        /* Forward to next hop's inbox (for relay processing) */
        if (net->inbox[route->next_hop].count < MYCO_MAX_OUTBOX) {
            /* Mark as relay packet — next tick will try to forward */
            pkt->dst = pkt->dst; /* keep original destination */
            net->inbox[route->next_hop].packets[
                net->inbox[route->next_hop].count++] = *pkt;
            return 0;
        }
    }

    net->total_packets_dropped++;
    return -1;
}

static void process_outboxes(MycoNetwork *net) {
    for (uint8_t a = 0; a < MYCO_MAX_AGENTS; a++) {
        if (!net->agents[a].alive) continue;

        while (net->outbox[a].count > 0) {
            MycoPacket *pkt = &net->outbox[a].packets[0];
            relay_packet(net, pkt);
            /* Shift remaining */
            net->outbox[a].count--;
            if (net->outbox[a].count > 0) {
                memmove(&net->outbox[a].packets[0],
                        &net->outbox[a].packets[1],
                        net->outbox[a].count * sizeof(MycoPacket));
            }
        }
    }
}

int myco_tick(MycoNetwork *net) {
    if (!net) return -1;
    net->tick++;

    /* Process outboxes (send/relay) */
    process_outboxes(net);

    /* Spore discovery */
    if (net->tick % MYCO_DISCOVERY_INTERVAL == 0) {
        for (uint8_t a = 0; a < MYCO_MAX_AGENTS; a++) {
            if (net->agents[a].alive && net->agents[a].is_relay) {
                broadcast_spore(net, a);
            }
        }
    }
    process_spores(net);

    /* Trust decay */
    for (uint8_t a = 0; a < MYCO_MAX_AGENTS; a++) {
        if (!net->agents[a].alive) continue;
        for (uint8_t b = 0; b < MYCO_MAX_AGENTS; b++) {
            if (a == b) continue;
            net->agents[a].trust_table[b] *= MYCO_TRUST_DECAY;
        }

        /* Energy recharge */
        if (net->agents[a].energy < net->agents[a].energy_max) {
            net->agents[a].energy += 0.05f;
            if (net->agents[a].energy > net->agents[a].energy_max)
                net->agents[a].energy = net->agents[a].energy_max;
        }

        /* Reset per-tick bandwidth */
        net->agents[a].bandwidth_used = 0.0f;
    }

    return 0;
}

int myco_deliver(MycoNetwork *net, uint8_t agent_id,
                 MycoPacket *out, uint8_t max) {
    if (!net || agent_id >= MYCO_MAX_AGENTS) return 0;
    int count = 0;
    while (net->inbox[agent_id].count > 0 && count < max) {
        out[count++] = net->inbox[agent_id].packets[0];
        net->inbox[agent_id].count--;
        if (net->inbox[agent_id].count > 0) {
            memmove(&net->inbox[agent_id].packets[0],
                    &net->inbox[agent_id].packets[1],
                    net->inbox[agent_id].count * sizeof(MycoPacket));
        }
        net->agents[agent_id].messages_received++;
    }
    return count;
}

void myco_stats(MycoNetwork *net, uint32_t *sent, uint32_t *relayed,
                uint32_t *delivered, uint32_t *dropped, uint32_t *routes) {
    if (sent) *sent = net->total_packets_sent;
    if (relayed) *relayed = net->total_packets_relayed;
    if (delivered) *delivered = net->total_packets_delivered;
    if (dropped) *dropped = net->total_packets_dropped;
    if (routes) *routes = net->routes_discovered;
}

/* ═══ Tests ═══ */

int myco_test(void) {
    int failures = 0;
    MycoNetwork net;

    /* Test 1: Init + add agents */
    myco_init(&net);
    for (int i = 0; i < 5; i++) {
        if (myco_add_agent(&net, i, 10.0f, true) != 0) {
            failures++; printf("FAIL add_agent %d\n", i);
        }
    }
    if (net.agent_count != 5) { failures++; printf("FAIL agent_count\n"); }

    /* Test 2: Trust initialization */
    float self_trust = myco_trust(&net, 0, 0);
    float other_trust = myco_trust(&net, 0, 1);
    if (self_trust < 0.99f || self_trust > 1.01f) {
        failures++; printf("FAIL self_trust: %f\n", self_trust);
    }
    if (other_trust < 0.49f || other_trust > 0.51f) {
        failures++; printf("FAIL other_trust: %f\n", other_trust);
    }

    /* Test 3: Trust update clamping */
    myco_trust_update(&net, 0, 1, 999.0f);
    if (myco_trust(&net, 0, 1) > 1.01f) {
        failures++; printf("FAIL trust upper clamp\n");
    }
    myco_trust_update(&net, 0, 1, -999.0f);
    if (myco_trust(&net, 0, 1) < -0.01f) {
        failures++; printf("FAIL trust lower clamp\n");
    }

    /* Test 4: Direct send + deliver */
    myco_init(&net);
    for (int i = 0; i < 5; i++)
        myco_add_agent(&net, i, 10.0f, true);
    uint8_t msg[] = {0xDE, 0xAD, 0xBE, 0xEF};
    myco_send(&net, 0, 1, 0, msg, 4, 4);
    myco_tick(&net);

    MycoPacket delivered[4];
    int n = myco_deliver(&net, 1, delivered, 4);
    if (n != 1) { failures++; printf("FAIL deliver count: %d\n", n); }
    else {
        if (delivered[0].payload_len != 4) {
            failures++; printf("FAIL payload_len\n");
        }
        if (memcmp(delivered[0].payload, msg, 4) != 0) {
            failures++; printf("FAIL payload content\n");
        }
        if (delivered[0].hop_count != 1) {
            failures++; printf("FAIL hop_count: %d\n", delivered[0].hop_count);
        }
    }

    /* Test 5: Broadcast */
    myco_init(&net);
    for (int i = 0; i < 5; i++)
        myco_add_agent(&net, i, 10.0f, true);
    int bc = myco_broadcast(&net, 0, 1, msg, 4);
    if (bc != 4) { failures++; printf("FAIL broadcast count: %d\n", bc); }
    myco_tick(&net);

    int total_delivered = 0;
    for (int i = 1; i < 5; i++) {
        MycoPacket p[4];
        total_delivered += myco_deliver(&net, i, p, 4);
    }
    if (total_delivered != 4) {
        failures++; printf("FAIL broadcast delivery: %d\n", total_delivered);
    }

    /* Test 6: Trust decay */
    myco_init(&net);
    myco_add_agent(&net, 0, 10.0f, true);
    myco_add_agent(&net, 1, 10.0f, true);
    float t_before = myco_trust(&net, 0, 1);
    for (int i = 0; i < 1000; i++) myco_tick(&net);
    float t_after = myco_trust(&net, 0, 1);
    if (t_after >= t_before) {
        failures++; printf("FAIL trust decay: before=%f after=%f\n", t_before, t_after);
    }

    /* Test 7: Spore discovery creates routes */
    myco_init(&net);
    for (int i = 0; i < 5; i++)
        myco_add_agent(&net, i, 10.0f, true);
    /* Run enough ticks for spore discovery */
    for (int i = 0; i < 200; i++) myco_tick(&net);
    uint32_t routes;
    myco_stats(&net, NULL, NULL, NULL, NULL, &routes);
    if (routes == 0) {
        failures++; printf("FAIL spore routes: 0 routes discovered\n");
    }

    /* Test 8: Energy cost per hop */
    myco_init(&net);
    myco_add_agent(&net, 0, 10.0f, true);
    myco_add_agent(&net, 1, 10.0f, true);
    myco_send(&net, 0, 1, 0, msg, 4, 4);
    myco_tick(&net);
    MycoPacket p[4];
    myco_deliver(&net, 1, p, 4);
    if (p[0].energy_cost < 0.001f) {
        failures++; printf("FAIL energy_cost: %f\n", p[0].energy_cost);
    }

    /* Test 9: Nutrient accumulation */
    if (p[0].nutrient < 0.001f) {
        failures++; printf("FAIL nutrient: %f\n", p[0].nutrient);
    }

    /* Test 10: Stats */
    myco_init(&net);
    for (int i = 0; i < 3; i++)
        myco_add_agent(&net, i, 10.0f, true);
    myco_send(&net, 0, 1, 0, msg, 2, 4);
    myco_send(&net, 0, 2, 0, msg, 2, 4);
    myco_tick(&net);
    uint32_t sent, delivered_s;
    myco_stats(&net, &sent, NULL, &delivered_s, NULL, NULL);
    if (sent != 2) { failures++; printf("FAIL stats sent: %d\n", sent); }
    if (delivered_s != 2) { failures++; printf("FAIL stats delivered: %d\n", delivered_s); }

    /* Test 11: Invalid inputs */
    if (myco_send(&net, 0, 99, 0, msg, 2, 4) != -1) {
        failures++; printf("FAIL invalid dst\n");
    }
    if (myco_send(&net, 99, 0, 0, msg, 2, 4) != -1) {
        failures++; printf("FAIL invalid src\n");
    }

    /* Test 12: TTL expiration */
    myco_init(&net);
    myco_add_agent(&net, 0, 10.0f, true);
    myco_add_agent(&net, 1, 10.0f, false); /* not a relay */
    /* Set trust to 0 so direct delivery fails */
    net.agents[0].trust_table[1] = 0.0f;
    myco_send(&net, 0, 1, 0, msg, 4, 1); /* ttl=1 */
    myco_tick(&net);
    /* Should be dropped since no route and low trust */
    MycoPacket pd[4];
    (void)myco_deliver(&net, 1, pd, 4);
    /* With trust=0, direct delivery fails. No relay available. Dropped. */
    /* Actually with trust=0 < 0.3 threshold, it should be dropped */

    printf("mycorrhizal_test: %d failures\n", failures);
    return failures;
}
