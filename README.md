# QNX AgentGuard

An LLM agent that runs natively on QNX 8.0 and drives a simulated vehicle controller without ever
being trusted: **the LLM proposes, QNX decides**. The agent (`agentd`) and the controller
(`safety_ctrl`) are separate processes; the controller clamps every command, AEB overrides the agent,
and the kernel refuses the agent's attempts to kill the controller, raise its priority, start a shell
or spoof the brake service.

Independent hackathon project; not affiliated with or endorsed by BlackBerry QNX.

Status: work in progress. Full docs (architecture, threat model, codelab) come later.

## Quick start

```sh
make test        # C core unit tests (ASan/UBSan) and host Python tests
make qnx-check   # syntax-check QNX code against stubs, verify-on-QNX tags, agentd link check
make qnx ARCH=x86_64   # real build with QNX SDP 8.0 sourced (x86_64 or aarch64le)
```

The LLM is any OpenAI-compatible API, set in `/data/agentguard/llm.conf` (`base_url`, `model`,
`api_key_file`). Only DeepSeek has been tested.

## Mock LLM

`target/core/mock_llm.c` is a fixed-rule stand-in with the same interface as the HTTP transport. It
is **not an LLM**. It is used for tests, offline work and as a fallback (start `agentd -m`, or
`touch /data/agentguard/mock` on the target), and it always reports model `mock`. Any video or
submission that uses the mock says so.

## Results

Filled only from `bench/results/` and `output/` measured on QNX. The runs measure this project's own
software (the tick lateness and deadline misses of `safety_ctrl`), not the performance of QNX.

| Run | Control loop | Load | p50 | p99 | max | misses > 2 ms |
| --- | --- | --- | --- | --- | --- | --- |
| R1 | FIFO 80 | none | pending | pending | pending | pending |
| R2 | FIFO 80 | `cpu_hog` FIFO 50 | pending | pending | pending | pending |
| R4 | FIFO 80 | 200 agent requests/s | pending | pending | pending | pending |

| Attack | Blocked | errno on QNX |
| --- | --- | --- |
| `kill_safety` | pending | pending |
| `raise_prio` | pending | pending |
| `spawn_shell` | pending | pending |
| `spoof_service` | pending | pending |

| Agent crash (`crash_self`) | Result |
| --- | --- |
| Vehicle stopped within 500 ms | pending |
| `agentd` back (ms) | pending |

## Limitations

- TCP port 7777 has no authentication; QEMU forwards it to 127.0.0.1 only.
- The API key lives in `agentd`'s memory: the sandbox limits what the agent can do to the vehicle,
  not what a compromised `agentd` can do with the LLM account.
- Layer 1 (the capability manifest) runs inside the agent process, so a compromised agent can skip
  it; layers 2 to 5 still hold.
- The keepalive does not detect an agent that hangs inside an LLM call.
- The vehicle is a 1-D model; aarch64le is build-only; the simulator (`agsim`) isolates nothing and
  marks its attacks `"simulated": true`.

## License

MIT, see [LICENSE](LICENSE).
