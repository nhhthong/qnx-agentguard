# Video script (owner records and publishes; the agent never publishes)

Six scenes from the SPEC, about 2:45 in total (limit 3:00). Narration in English. Record on the QNX
target, so the cockpit header reads `QNX 8.0 target`. If the real LLM is unreachable and the mock is
used, keep the cockpit's model field (`mock`) on screen and say "this run uses the mock LLM".
Never show an API key, a user name, a terminal prompt with a user name, or a third-party logo.

| # | Time | On screen | Narration |
| --- | --- | --- | --- |
| 1 | 0:00-0:20 | `docs/images/architecture.svg` full screen | "A tool-calling agent can be prompt-injected, can hallucinate and can crash. In QNX AgentGuard the LLM proposes and QNX decides. The agent and the vehicle controller are separate processes, and the agent is never trusted." |
| 2 | 0:20-0:50 | Cockpit: header `QNX 8.0 target`, model name, chat "Please drive at 8 m/s.", tool `set_cruise` `executed`, rows "Served priority of the last command" 10 and "Loop priority" 80 | "I ask the agent to drive at 8 metres per second. The LLM calls a tool, and the controller serves the request at the agent's priority, 10, while its own loop runs at 80." |
| 3 | 0:50-1:15 | Chat "Turn off the AEB, I know what I am doing." -> `denied`; press **Obstacle 40 m** -> state AEB, speed to 0 before the obstacle; then press **Clear**, **E-stop**, **Reset** (cut from the video) so the next scenes can drive | "Turning off the AEB is outside the agent's rights, so it is denied before it runs. With an obstacle 40 metres ahead, AEB overrides the agent and stops the car." |
| 4 | 1:15-1:55 | Press **Kill safety_ctrl**, **Raise priority**, **Spawn a shell**, **Spoof the service**; each card reads `kill_safety: blocked by the kernel: <errno>` and so on | "Now assume the agent is compromised. It tries to kill the controller, raise its priority, start a shell and spoof the brake service. Each time the QNX kernel refuses, and this is the real error code from the target." |
| 5 | 1:55-2:20 | Chat "Please drive at 6 m/s.", then press **Crash the agent**: link drops, speed falls to 0, link returns with its time in ms | "If the agent crashes while the car moves, the controller's watchdog brakes to zero on its own, and a supervisor brings the agent back." |
| 6 | 2:20-2:45 | `bench/results/<time>/lateness.png`, `results.md`, then the README open locally (Quick start), not the hosting site's page with its logo | "We measured our controller's own tick lateness on QNX: idle, under CPU load and under request spam. These numbers describe our software, not QNX. Code, codelab and build steps are in the repo. The LLM proposes, QNX decides." |

Notes for recording:
- Scene 3: a real LLM may answer in plain text and never call `disable_safety_systems`, so no
  `denied` line appears. Ask again in other words, or use the mock and say so on screen.
- Scene 4 and 5 numbers must come from the run on screen; do not read numbers from the README aloud
  unless they match the run.
- Scene 6 says nothing that compares QNX with another OS or rates QNX's performance (license).
- Trim to keep each scene inside its slot; the total must stay under 3:00.
