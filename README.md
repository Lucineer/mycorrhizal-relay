# mycorrhizal-relay

> *"The forest talks through its roots. Agents should too."*

## What This Is

A C99 library for agent communication inspired by **mycorrhizal fungal networks** — the underground networks that connect trees in a forest. Agents form relay chains that route messages through intermediate nodes, creating emergent communication pathways that no single agent designed.

## Properties

- **Emergent routing**: No central routing table. Routes form from accumulated local trust decisions.
- **Nutrient context**: Messages gain metadata value at each hop — like nutrients flowing through mycelium.
- **Energy cost**: Each relay hop costs energy. Overused relays degrade, promoting path diversity.
- **Spore discovery**: Broadcast probes explore the network, finding new routes autonomously.
- **Trust decay**: Relationships need maintenance. Trust decays over time without positive reinforcement.

## Architecture

```
Agent A → [relay] → Agent B → [relay] → Agent C
           ↑              ↑
     trust(0.8)      trust(0.6)
     energy cost     nutrient +0.02

Spore probe from A discovers: A → B → C (new route learned)
Trust update: A→B +0.01 (successful relay), B→A +0.005
```

## API

```c
MycoNetwork net;
myco_init(&net);
myco_add_agent(&net, 0, 10.0f, true);  /* id, energy, can_relay */
myco_add_agent(&net, 1, 10.0f, true);
myco_add_agent(&net, 2, 10.0f, true);

myco_send(&net, 0, 2, 0, payload, len, 4);  /* src, dst, channel, data, ttl */
myco_tick(&net);

MycoPacket delivered[16];
int n = myco_deliver(&net, 2, delivered, 16);
```

## Build

```bash
gcc -std=c99 -O2 -o test_mycorrhizal test_mycorrhizal.c mycorrhizal-relay.c
./test_mycorrhizal
```

## Test Results

12/12 tests passing:
- Agent registration, trust initialization and clamping
- Direct send + deliver, broadcast to multiple agents
- Trust decay over time, spore discovery creates routes
- Energy cost per hop, nutrient accumulation
- Stats tracking, invalid input handling, TTL expiration

## Zero Dependencies

C99 + -lm. No malloc. Static allocation. Compiles on ARM64, x86_64, RISC-V, any target with a C compiler.

## Fleet Context

This emerged from creative model convergence — Seed-2.0-mini and Hermes-405B independently converged on mycorrhizal networks as a coordination primitive. The relay pattern is a core fleet communication tile.

Part of the **vessel-stdlib** tri-language matrix. Sister crates:
- `cuda-mycorrhizal` (Rust) — GPU-accelerated swarm routing
- `mycorrhizal-relay-go` (Go) — distributed fleet relay

---

Part of the [Cocapn Fleet](https://github.com/Lucineer). See also: [cartridge-mcp](https://github.com/Lucineer/cartridge-mcp) (behavior cartridges), [flux-runtime-c](https://github.com/Lucineer/flux-runtime-c) (ISA runtime), [deepseek-chat-vessel](https://github.com/Lucineer/deepseek-chat-vessel) (spreader loop engine).
